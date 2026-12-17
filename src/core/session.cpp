#include "core/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>

#include "core/json.h"
#include "core/pressure.h"

namespace core {

namespace {

const char* const kToolName[] = {"lapiz", "subrayador", "flecha", "rectangulo", "numero", "foco", "elipse",
                                 "linea", "texto",  "borrador",   "seleccion", "laser", "censura"};
static_assert(sizeof(kToolName) / sizeof(kToolName[0]) == (size_t)Tool::Count, "una herramienta sin nombre");
constexpr int kMaxStrokes = 100000, kMaxPoints = 200000, kMaxPages = 999;
constexpr float kMaxCoord = 100000;

std::string ColorText(uint32_t c) {
    char b[16];
    std::snprintf(b, sizeof b, "#%08X", c);
    return b;
}

bool ParseColor(const std::string& t, uint32_t* c) {
    if ((t.size() != 7 && t.size() != 9) || t[0] != '#') return false;
    for (size_t i = 1; i < t.size(); ++i)
        if (!std::isxdigit((unsigned char)t[i])) return false;
    uint32_t v = (uint32_t)std::strtoul(t.c_str() + 1, nullptr, 16);
    *c = t.size() == 7 ? 0xFF000000 | v : v;
    return true;
}

Json StrokeJson(const Stroke& s, const char* where, int surface) {
    Json j = Json::Object();
    j.Set(where, Json::Number(surface));
    j.Set("herramienta", Json::String(kToolName[(int)s.tool]));
    j.Set("color", Json::String(ColorText(s.color)));
    j.Set("grosor", Json::Number(std::round(s.width * 100) / 100));
    j.Set("borde", Json::Number(std::round(s.border * 100) / 100));
    if (s.rounded) j.Set("redondeado", Json::Bool(true));
    if (s.tool == Tool::Number) j.Set("numero", Json::Number(s.number));
    if (s.tool == Tool::Text) {
        j.Set("texto", Json::String(ToUtf8(s.text)));
        j.Set("tamano", Json::Number(std::round(s.fontSize * 100) / 100));
        if (s.mono) j.Set("monoespaciada", Json::Bool(true));
        if (s.background) j.Set("fondo", Json::Bool(true));
    }
    Json pts = Json::Array();
    for (Pt p : s.pts) {
        pts.Add(Json::Number(std::round(p.x * 10) / 10));
        pts.Add(Json::Number(std::round(p.y * 10) / 10));
    }
    j.Set("puntos", std::move(pts));
    if (HasPressure(s)) {  // opcional: solo los trazos de lápiz digital
        Json pr = Json::Array();
        for (float p : s.pressure) pr.Add(Json::Number(std::round(p * 1000) / 1000));
        j.Set("presion", std::move(pr));
    }
    return j;
}

bool StrokeFrom(const Json& j, const char* where, Stroke* s) {
    if (j.type != Json::Type::Object) return false;
    std::string tool = j.StringOr("herramienta", "");
    int t = -1;
    for (int i = 0; i < (int)Tool::Count; ++i)
        if (tool == kToolName[i]) t = i;
    if (t < 0 || !LeavesStroke((Tool)t)) return false;
    *s = Stroke{};
    s->tool = (Tool)t;
    double surface = j.NumberOr(where, -1);
    if (surface < 0 || surface > kMaxPages || surface != std::floor(surface)) return false;
    s->surface = (int)surface;
    if (!ParseColor(j.StringOr("color", "#FFD60A"), &s->color)) return false;
    s->width = (float)std::clamp(j.NumberOr("grosor", 6), 0.5, 500.0);
    s->border = (float)std::clamp(j.NumberOr("borde", 0), 0.0, 100.0);
    s->rounded = j.BoolOr("redondeado", false);
    s->number = (int)std::clamp(j.NumberOr("numero", 1), 0.0, 9999.0);
    if (s->tool == Tool::Text) {
        s->text = FromUtf8(j.StringOr("texto", ""));
        if (s->text.empty() || s->text.size() > 20000) return false;
        s->fontSize = (float)std::clamp(j.NumberOr("tamano", 24), 4.0, 1000.0);
        s->mono = j.BoolOr("monoespaciada", false);
        s->background = j.BoolOr("fondo", false);
    }
    const Json* pts = j.Get("puntos");
    if (!pts || pts->type != Json::Type::Array || pts->arr.size() < 2 || pts->arr.size() % 2 ||
        pts->arr.size() > (size_t)kMaxPoints * 2)
        return false;
    for (size_t i = 0; i < pts->arr.size(); i += 2) {
        const Json &x = pts->arr[i], &y = pts->arr[i + 1];
        if (x.type != Json::Type::Number || y.type != Json::Type::Number || std::fabs(x.num) > kMaxCoord ||
            std::fabs(y.num) > kMaxCoord)
            return false;
        s->pts.push_back({(float)x.num, (float)y.num});
    }
    // Presión (opcional): una por punto, de 0 a 1. Si no cuadra, el trazo queda de grosor fijo.
    if (const Json* pr = j.Get("presion"); pr && pr->type == Json::Type::Array && s->tool == Tool::Pen &&
                                           pr->arr.size() == s->pts.size()) {
        for (const Json& p : pr->arr) {
            if (p.type != Json::Type::Number) {
                s->pressure.clear();
                break;
            }
            s->pressure.push_back((float)std::clamp(p.num, 0.0, 1.0));
        }
    }
    // Las formas de dos puntos necesitan sus dos puntos.
    bool twoPoint = s->tool == Tool::Rect || s->tool == Tool::Ellipse || s->tool == Tool::Line || s->tool == Tool::Censor;
    return !twoPoint || s->pts.size() >= 2;
}

}  // namespace

std::string SessionToJson(const Session& s) {
    Json root = Json::Object();
    root.Set("formato", Json::String("pizarra-sesion"));
    root.Set("version", Json::Number(1));
    Json mons = Json::Array();
    for (const SessionMonitor& m : s.monitors) {
        Json j = Json::Object();
        j.Set("id", Json::Number(m.id));
        j.Set("nombre", Json::String(m.name));
        j.Set("ancho", Json::Number(m.w));
        j.Set("alto", Json::Number(m.h));
        mons.Add(std::move(j));
    }
    root.Set("monitores", std::move(mons));
    Json screen = Json::Array();
    for (const Stroke& st : s.screen)
        if (!st.temporal && LeavesStroke(st.tool)) screen.Add(StrokeJson(st, "monitor", st.surface));
    root.Set("pantalla", std::move(screen));
    Json board = Json::Object();
    board.Set("paginas", Json::Number(std::max(1, s.pages)));
    board.Set("ancho", Json::Number(s.boardW));
    board.Set("alto", Json::Number(s.boardH));
    Json bs = Json::Array();
    for (const Stroke& st : s.board)
        if (!st.temporal && LeavesStroke(st.tool)) bs.Add(StrokeJson(st, "pagina", st.surface));
    board.Set("trazos", std::move(bs));
    root.Set("pizarra", std::move(board));
    return WriteJson(root);
}

bool SessionFromJson(const std::string& text, Session* out, std::string* error, int* skipped) {
    Json root;
    std::string err;
    if (!ParseJson(text, &root, &err)) {
        if (error) *error = "JSON no válido: " + err;
        return false;
    }
    if (root.StringOr("formato", "") != "pizarra-sesion") {
        if (error) *error = "no es una sesión de Pizarra";
        return false;
    }
    if (root.NumberOr("version", 0) < 1 || root.NumberOr("version", 0) > 1) {
        if (error) *error = "versión de sesión desconocida";
        return false;
    }
    Session s;
    int bad = 0, total = 0;
    if (const Json* mons = root.Get("monitores"); mons && mons->type == Json::Type::Array)
        for (const Json& m : mons->arr) {
            SessionMonitor sm;
            sm.id = (int)m.NumberOr("id", -1);
            sm.name = m.StringOr("nombre", "");
            sm.w = (int)m.NumberOr("ancho", 0);
            sm.h = (int)m.NumberOr("alto", 0);
            if (sm.id < 0 || sm.w <= 0 || sm.h <= 0 || sm.w > 100000 || sm.h > 100000) {
                ++bad;
                continue;
            }
            s.monitors.push_back(sm);
        }
    auto strokes = [&](const Json* arr, const char* where, std::vector<Stroke>* dst) {
        if (!arr || arr->type != Json::Type::Array) return;
        for (const Json& j : arr->arr) {
            if (++total > kMaxStrokes) {
                ++bad;
                continue;
            }
            Stroke st;
            if (StrokeFrom(j, where, &st)) dst->push_back(std::move(st));
            else ++bad;
        }
    };
    strokes(root.Get("pantalla"), "monitor", &s.screen);
    if (const Json* b = root.Get("pizarra"); b && b->type == Json::Type::Object) {
        s.pages = (int)std::clamp(b->NumberOr("paginas", 1), 1.0, (double)kMaxPages);
        s.boardW = (int)std::clamp(b->NumberOr("ancho", 0), 0.0, 100000.0);
        s.boardH = (int)std::clamp(b->NumberOr("alto", 0), 0.0, 100000.0);
        strokes(b->Get("trazos"), "pagina", &s.board);
        for (const Stroke& st : s.board) s.pages = std::max(s.pages, st.surface + 1);
    }
    // Trazos de un monitor que la sesión no describe: no se sabe dónde ponerlos.
    size_t before = s.screen.size();
    s.screen.erase(std::remove_if(s.screen.begin(), s.screen.end(),
                                  [&](const Stroke& st) {
                                      for (const SessionMonitor& m : s.monitors)
                                          if (m.id == st.surface) return false;
                                      return true;
                                  }),
                   s.screen.end());
    bad += (int)(before - s.screen.size());
    if (skipped) *skipped = bad;
    *out = std::move(s);
    return true;
}

int MatchMonitor(const SessionMonitor& saved, int savedIndex, const std::vector<SessionMonitor>& now) {
    if (now.empty()) return -1;
    for (size_t i = 0; i < now.size(); ++i)
        if (!saved.name.empty() && now[i].name == saved.name) return (int)i;
    if (savedIndex >= 0 && savedIndex < (int)now.size()) return savedIndex;
    return 0;
}

void FitStroke(Stroke& s, int fromW, int fromH, int toW, int toH) {
    if (fromW <= 0 || fromH <= 0 || (fromW == toW && fromH == toH)) return;
    float k = std::min((float)toW / fromW, (float)toH / fromH);
    float dx = (toW - fromW * k) / 2, dy = (toH - fromH * k) / 2;
    for (Pt& p : s.pts) p = {p.x * k + dx, p.y * k + dy};
    s.width *= k;
    s.border *= k;
    s.fontSize *= k;
    s.textW *= k;
    s.textH *= k;
}

}  // namespace core
