#include "core/settings.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace core {

static std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

void Settings::Parse(const std::string& text) {
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = Trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Trim(line.substr(0, eq));
        if (!k.empty()) values_[k] = Trim(line.substr(eq + 1));
    }
}

std::string Settings::Serialize() const {
    std::string out = "# Ajustes de Pizarra. Una línea clave=valor por ajuste.\n";
    for (auto& [k, v] : values_) out += k + "=" + v + "\n";
    return out;
}

std::string Settings::Get(const std::string& key, const std::string& def) const {
    auto it = values_.find(key);
    return it == values_.end() ? def : it->second;
}

int Settings::GetInt(const std::string& key, int def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    char* end = nullptr;
    long v = std::strtol(it->second.c_str(), &end, 10);
    return (end && *end == 0 && !it->second.empty()) ? (int)v : def;
}

double Settings::GetDouble(const std::string& key, double def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    std::string s = it->second;
    for (char& c : s)
        if (c == ',') c = '.';  // admite «2,5»
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    return (end && *end == 0 && !s.empty()) ? v : def;
}

bool Settings::GetBool(const std::string& key, bool def) const {
    std::string v = Get(key, "");
    if (v == "1" || v == "si" || v == "sí" || v == "true") return true;
    if (v == "0" || v == "no" || v == "false") return false;
    return def;
}

void Settings::Set(const std::string& key, const std::string& value) { values_[key] = value; }
void Settings::SetInt(const std::string& key, int v) { values_[key] = std::to_string(v); }
void Settings::SetBool(const std::string& key, bool v) { values_[key] = v ? "1" : "0"; }
void Settings::SetDouble(const std::string& key, double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", v);
    values_[key] = b;
}

bool ParseHotkey(const std::string& text, HotkeySpec* out) {
    HotkeySpec h;
    std::string part;
    size_t pos = 0;
    while (true) {
        size_t plus = text.find('+', pos);
        part = Trim(text.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos));
        std::string up;
        for (char c : part) up += (char)std::toupper((unsigned char)c);
        if (plus == std::string::npos) {
            bool fkey = up.size() >= 2 && up[0] == 'F' && std::isdigit((unsigned char)up[1]);
            if (fkey) {
                int n = std::atoi(up.c_str() + 1);
                if (n < 1 || n > 24) return false;
            } else if (!(up.size() == 1 && std::isalnum((unsigned char)up[0]))) {
                return false;
            }
            h.key = up;
            break;
        }
        if (up == "CTRL" || up == "CONTROL") h.ctrl = true;
        else if (up == "ALT") h.alt = true;
        // toupper solo cambia ASCII: «Mayús» queda «MAYúS»
        else if (up == "SHIFT" || up == "MAYUS" || up == "MAY\xC3\xBAS" || up == "MAY\xC3\x9AS") h.shift = true;
        else if (up == "WIN") h.win = true;
        else return false;
        pos = plus + 1;
    }
    if (!h.ctrl && !h.alt && !h.win) return false;  // un atajo global necesita Ctrl, Alt o Win
    *out = h;
    return true;
}

std::string FormatHotkey(const HotkeySpec& h) {
    std::string s;
    if (h.ctrl) s += "Ctrl+";
    if (h.alt) s += "Alt+";
    if (h.shift) s += "Mayús+";
    if (h.win) s += "Win+";
    return s + h.key;
}

}  // namespace core
