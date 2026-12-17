#include "core/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace core {

Json Json::Number(double v) {
    Json j;
    j.type = Type::Number;
    j.num = v;
    return j;
}
Json Json::String(std::string v) {
    Json j;
    j.type = Type::String;
    j.str = std::move(v);
    return j;
}
Json Json::Bool(bool v) {
    Json j;
    j.type = Type::Bool;
    j.b = v;
    return j;
}
Json Json::Array() {
    Json j;
    j.type = Type::Array;
    return j;
}
Json Json::Object() {
    Json j;
    j.type = Type::Object;
    return j;
}
Json& Json::Add(Json v) {
    arr.push_back(std::move(v));
    return arr.back();
}
Json& Json::Set(const std::string& key, Json v) {
    for (auto& kv : obj)
        if (kv.first == key) return kv.second = std::move(v);
    obj.emplace_back(key, std::move(v));
    return obj.back().second;
}
const Json* Json::Get(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : obj)
        if (kv.first == key) return &kv.second;
    return nullptr;
}
double Json::NumberOr(const std::string& key, double def) const {
    const Json* v = Get(key);
    return v && v->type == Type::Number ? v->num : def;
}
std::string Json::StringOr(const std::string& key, const std::string& def) const {
    const Json* v = Get(key);
    return v && v->type == Type::String ? v->str : def;
}
bool Json::BoolOr(const std::string& key, bool def) const {
    const Json* v = Get(key);
    return v && v->type == Type::Bool ? v->b : def;
}

// ---------------------------------------------------------------- UTF-8

static void PutUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) {
        out += (char)c;
    } else if (c < 0x800) {
        out += (char)(0xC0 | c >> 6);
        out += (char)(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += (char)(0xE0 | c >> 12);
        out += (char)(0x80 | (c >> 6 & 63));
        out += (char)(0x80 | (c & 63));
    } else {
        out += (char)(0xF0 | c >> 18);
        out += (char)(0x80 | (c >> 12 & 63));
        out += (char)(0x80 | (c >> 6 & 63));
        out += (char)(0x80 | (c & 63));
    }
}

static void PutUtf16(std::wstring& out, uint32_t c) {
    if (c >= 0x10000) {
        c -= 0x10000;
        out += (wchar_t)(0xD800 + (c >> 10));
        out += (wchar_t)(0xDC00 + (c & 0x3FF));
    } else {
        out += (wchar_t)c;
    }
}

std::string ToUtf8(const std::wstring& w) {
    std::string out;
    for (size_t i = 0; i < w.size(); ++i) {
        uint32_t c = (uint16_t)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && (uint16_t)w[i + 1] >= 0xDC00 && (uint16_t)w[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + ((uint16_t)w[i + 1] - 0xDC00);
            ++i;
        } else if (c >= 0xD800 && c < 0xE000) {
            c = 0xFFFD;  // mitad suelta de un par
        }
        PutUtf8(out, c);
    }
    return out;
}

std::wstring FromUtf8(const std::string& s) {
    std::wstring out;
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (n < 0) {  // byte de continuación suelto o no válido
            PutUtf16(out, 0xFFFD);
            ++i;
            continue;
        }
        uint32_t cp = n == 0 ? c : n == 1 ? (c & 31u) : n == 2 ? (c & 15u) : (c & 7u);
        bool ok = true;
        for (int k = 1; k <= n; ++k) {
            if (i + k >= s.size() || ((unsigned char)s[i + k] >> 6) != 2) {
                ok = false;
                break;
            }
            cp = cp << 6 | ((unsigned char)s[i + k] & 63);
        }
        static const uint32_t kMin[] = {0, 0x80, 0x800, 0x10000};
        if (!ok || cp < kMin[n] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) {
            PutUtf16(out, 0xFFFD);
            ++i;
            continue;
        }
        PutUtf16(out, cp);
        i += n + 1;
    }
    return out;
}

// ---------------------------------------------------------------- lectura

namespace {

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string err;

    bool Fail(const char* what) {
        if (err.empty()) {
            char b[96];
            std::snprintf(b, sizeof b, "%s (posición %zu)", what, i);
            err = b;
        }
        return false;
    }
    void Space() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool Lit(const char* w) {
        size_t n = 0;
        while (w[n]) ++n;
        if (s.compare(i, n, w) != 0) return false;
        i += n;
        return true;
    }
    bool Hex4(uint32_t* v) {
        if (i + 4 > s.size()) return Fail("escape \\u incompleto");
        *v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i++];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return Fail("escape \\u no válido");
            *v = *v << 4 | d;
        }
        return true;
    }
    bool Str(std::string* out) {
        ++i;  // comilla
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if ((unsigned char)c < 0x20) return Fail("carácter de control en un texto");
            if (c != '\\') {
                *out += c;
                continue;
            }
            if (i >= s.size()) break;
            char e = s[i++];
            switch (e) {
            case '"': *out += '"'; break;
            case '\\': *out += '\\'; break;
            case '/': *out += '/'; break;
            case 'b': *out += '\b'; break;
            case 'f': *out += '\f'; break;
            case 'n': *out += '\n'; break;
            case 'r': *out += '\r'; break;
            case 't': *out += '\t'; break;
            case 'u': {
                uint32_t v;
                if (!Hex4(&v)) return false;
                if (v >= 0xD800 && v < 0xDC00 && i + 1 < s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    size_t save = i;
                    i += 2;
                    uint32_t lo;
                    if (!Hex4(&lo)) return false;
                    if (lo >= 0xDC00 && lo < 0xE000) v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                    else i = save;
                }
                if (v >= 0xD800 && v < 0xE000) v = 0xFFFD;
                PutUtf8(*out, v);
                break;
            }
            default: return Fail("escape desconocido");
            }
        }
        return Fail("texto sin cerrar");
    }
    bool Value(Json* v, int depth) {
        if (depth > 64) return Fail("demasiado anidado");
        Space();
        if (i >= s.size()) return Fail("falta un valor");
        char c = s[i];
        if (c == '{') {
            *v = Json::Object();
            ++i;
            Space();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            for (;;) {
                Space();
                if (i >= s.size() || s[i] != '"') return Fail("se esperaba una clave");
                std::string key;
                if (!Str(&key)) return false;
                Space();
                if (i >= s.size() || s[i] != ':') return Fail("se esperaba ':'");
                ++i;
                Json item;
                if (!Value(&item, depth + 1)) return false;
                v->obj.emplace_back(std::move(key), std::move(item));
                Space();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') {
                    ++i;
                    return true;
                }
                return Fail("se esperaba ',' o '}'");
            }
        }
        if (c == '[') {
            *v = Json::Array();
            ++i;
            Space();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            for (;;) {
                Json item;
                if (!Value(&item, depth + 1)) return false;
                v->arr.push_back(std::move(item));
                Space();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') {
                    ++i;
                    return true;
                }
                return Fail("se esperaba ',' o ']'");
            }
        }
        if (c == '"') {
            *v = Json::String("");
            return Str(&v->str);
        }
        if (Lit("true")) {
            *v = Json::Bool(true);
            return true;
        }
        if (Lit("false")) {
            *v = Json::Bool(false);
            return true;
        }
        if (Lit("null")) {
            *v = Json();
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            size_t start = i;
            if (s[i] == '-') ++i;
            while (i < s.size() && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == 'e' || s[i] == 'E' ||
                                    s[i] == '+' || s[i] == '-'))
                ++i;
            std::string num = s.substr(start, i - start);
            char* end = nullptr;
            double d = std::strtod(num.c_str(), &end);
            if (!end || *end || !std::isfinite(d)) return Fail("número no válido");
            *v = Json::Number(d);
            return true;
        }
        return Fail("valor no válido");
    }
};

void WriteString(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", c);
                out += b;
            } else {
                out += (char)c;
            }
        }
    }
    out += '"';
}

void WriteNumber(std::string& out, double d) {
    char b[32];
    if (std::fabs(d - std::round(d)) < 1e-9 && std::fabs(d) < 1e15) std::snprintf(b, sizeof b, "%.0f", d);
    else std::snprintf(b, sizeof b, "%.6g", d);
    out += b;
}

// Arrays de números en una sola línea (los puntos de un trazo); lo demás, sangrado.
void Write(std::string& out, const Json& v, int indent) {
    auto nl = [&](int n) {
        out += '\n';
        out.append((size_t)n * 2, ' ');
    };
    switch (v.type) {
    case Json::Type::Null: out += "null"; break;
    case Json::Type::Bool: out += v.b ? "true" : "false"; break;
    case Json::Type::Number: WriteNumber(out, v.num); break;
    case Json::Type::String: WriteString(out, v.str); break;
    case Json::Type::Array: {
        bool flat = true;
        for (const Json& e : v.arr) flat &= e.type == Json::Type::Number;
        out += '[';
        for (size_t k = 0; k < v.arr.size(); ++k) {
            if (k) out += flat ? ", " : ",";
            if (!flat) nl(indent + 1);
            Write(out, v.arr[k], indent + 1);
        }
        if (!flat && !v.arr.empty()) nl(indent);
        out += ']';
        break;
    }
    case Json::Type::Object:
        out += '{';
        for (size_t k = 0; k < v.obj.size(); ++k) {
            if (k) out += ',';
            nl(indent + 1);
            WriteString(out, v.obj[k].first);
            out += ": ";
            Write(out, v.obj[k].second, indent + 1);
        }
        if (!v.obj.empty()) nl(indent);
        out += '}';
        break;
    }
}

}  // namespace

bool ParseJson(const std::string& text, Json* out, std::string* error) {
    Parser p{text};
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        p.i = 3;  // BOM de UTF-8
    Json v;
    bool ok = p.Value(&v, 0);
    if (ok) {
        p.Space();
        if (p.i != text.size()) ok = p.Fail("sobra texto al final");
    }
    if (!ok) {
        if (error) *error = p.err;
        return false;
    }
    *out = std::move(v);
    return true;
}

std::string WriteJson(const Json& v) {
    std::string out;
    Write(out, v, 0);
    out += '\n';
    return out;
}

}  // namespace core
