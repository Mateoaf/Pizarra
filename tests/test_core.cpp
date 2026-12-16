// Pruebas del núcleo, sin framework. Devuelve 0 si todo pasa.
#include <cmath>
#include <cstdio>
#include <string>

#include "core/geom.h"
#include "core/ink.h"
#include "core/scene.h"
#include "core/settings.h"

using namespace core;

static int g_fails = 0, g_checks = 0;
#define CHECK(...)                                                            \
    do {                                                                      \
        ++g_checks;                                                           \
        if (!(__VA_ARGS__)) {                                                 \
            ++g_fails;                                                        \
            std::printf("  FALLA %s:%d: %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
        }                                                                     \
    } while (0)
#define NEAR(a, b) CHECK(std::fabs((a) - (b)) < 1e-3)

static Stroke Line(float x0, float y0, float x1, float y1, int surface = 0, bool temporal = false) {
    Stroke s;
    s.surface = surface;
    s.temporal = temporal;
    s.pts = {{x0, y0}, {x1, y1}};
    return s;
}

static void Geometry() {
    std::printf("geometría\n");
    NEAR(Dist({0, 0}, {3, 4}), 5);
    NEAR(DistToSegment({5, 5}, {0, 0}, {10, 0}), 5);
    NEAR(DistToSegment({-3, 4}, {0, 0}, {10, 0}), 5);  // fuera del segmento: al extremo
    Box b = Bounds({{3, 4}, {-1, 10}, {7, 2}});
    NEAR(b.l, -1); NEAR(b.t, 2); NEAR(b.r, 7); NEAR(b.b, 10);
    CHECK(Union(Box{}, b).l == b.l);
    CHECK(!Intersects({0, 0, 10, 10}, {10, 0, 20, 10}));  // bordes que se tocan no se cortan
    CHECK(Intersects({0, 0, 10, 10}, {9, 9, 20, 20}));
    CHECK(Box{5, 5, 5, 9}.Empty());

    std::vector<Pt> pts{{0, 0}};
    CHECK(!AcceptPoint(pts, {0.5f, 0.5f}, 1.5f));
    CHECK(AcceptPoint(pts, {2, 0}, 1.5f));

    auto q = SmoothPath({{0, 0}, {10, 0}, {20, 10}});
    CHECK(q.size() == 2);
    NEAR(q[0].end.x, 15); NEAR(q[0].end.y, 5);  // punto medio
    NEAR(q[1].end.x, 20); NEAR(q[1].end.y, 10);  // acaba en el último punto
    CHECK(SmoothPath({{1, 1}}).empty());

    std::vector<Pt> l{{0, 0}, {10, 0}, {10, 10}};
    NEAR(PathLength(l), 20);
    auto t = TrimEnd(l, 4);
    CHECK(t.size() == 3); NEAR(t.back().y, 6);
    t = TrimEnd(l, 15);
    CHECK(t.size() == 2); NEAR(t.back().x, 5);
    Pt p = PointFromEnd(l, 12);
    NEAR(p.x, 8); NEAR(p.y, 0);

    CHECK(!IsCurved({{0, 0}, {50, 3}, {100, 0}}));     // casi recto
    CHECK(IsCurved({{0, 0}, {50, 40}, {100, 0}}));     // arco
    CHECK(!IsCurved({{0, 0}, {100, 0}}));

    ArrowHead h = MakeArrowHead({0, 0}, {100, 0}, 6);
    NEAR(h.tip.x, 100);
    NEAR(h.base.x, 100 - ArrowHeadLength(6));
    CHECK(h.left.y * h.right.y < 0);  // a cada lado
}

static void Widths() {
    std::printf("grosor y 720p\n");
    NEAR(ScaleTo720(1280, 720), 1);
    NEAR(ScaleTo720(1920, 1080), 2.f / 3);
    NEAR(ScaleTo720(1920, 1200), 0.6f);       // 16:10: manda el alto
    NEAR(ScaleTo720(2560, 1600), 0.45f);
    NEAR(WidthPx(4, 1920, 1080), 6);
    // al reducir a 720p, cualquier grosor de referencia ≥ 2 sigue midiendo ≥ 2 px
    for (int w : {1280, 1920, 2560, 3840})
        for (int ref = 2; ref <= 16; ++ref) CHECK(WidthPx((float)ref, w, w * 9 / 16) * ScaleTo720(w, w * 9 / 16) >= ref - 1e-3);
    CHECK(BorderPx(2, 2560, 1600) * 0.45f >= 1 - 1e-3);  // el borde mide al menos 1 px a 720p
}

static void Undo() {
    std::printf("deshacer y rehacer\n");
    Scene sc;
    std::vector<Change> ch;
    uint32_t a = sc.Add(Line(0, 0, 10, 10), &ch);
    uint32_t b = sc.Add(Line(20, 20, 30, 30, 1), &ch);
    CHECK(a < b);
    CHECK(ch.size() == 2 && ch[1].surface == 1);
    CHECK(sc.Strokes().size() == 2);

    ch.clear();
    CHECK(sc.Undo(&ch));
    CHECK(sc.Strokes().size() == 1 && sc.Strokes()[0].id == a);
    CHECK(ch.size() == 1 && ch[0].surface == 1);
    CHECK(sc.Redo(&ch));
    CHECK(sc.Strokes().size() == 2 && sc.Strokes()[1].id == b);
    CHECK(!sc.Redo(&ch));

    // una acción nueva borra lo que se podía rehacer
    sc.Undo(&ch);
    sc.Add(Line(1, 1, 2, 2), &ch);
    CHECK(!sc.CanRedo());

    // borrar todo se deshace y conserva el orden
    Scene s2;
    for (int i = 0; i < 5; ++i) s2.Add(Line((float)i, 0, (float)i + 1, 1), nullptr);
    ch.clear();
    CHECK(s2.ClearAll(&ch));
    CHECK(s2.Strokes().empty() && ch.size() == 5);
    CHECK(!s2.ClearAll(&ch));  // nada que borrar: no añade historial
    CHECK(s2.Undo(&ch));
    CHECK(s2.Strokes().size() == 5);
    for (size_t i = 1; i < 5; ++i) CHECK(s2.Strokes()[i - 1].id < s2.Strokes()[i].id);
    CHECK(s2.Redo(&ch) && s2.Strokes().empty());
    CHECK(s2.Undo(&ch) && s2.Undo(&ch));
    CHECK(s2.Strokes().size() == 4);  // deshace también el último trazo

    CHECK(sc.HasStrokes(0) && !sc.HasStrokes(1) && !Scene().HasStrokes(0));
}

static void Temporal() {
    std::printf("tinta temporal en el documento\n");
    Scene sc;
    std::vector<Change> ch;
    sc.Add(Line(0, 0, 1, 1), nullptr);
    sc.Add(Line(0, 0, 2, 2, 0, true), nullptr);
    sc.Add(Line(0, 0, 3, 3, 0, true), nullptr);
    CHECK(sc.HasTemporal());
    sc.ExpireTemporal(&ch);
    CHECK(sc.Strokes().size() == 1 && !sc.HasTemporal());
    CHECK(ch.size() == 2 && ch[0].temporal);
    // el historial ya no tiene los trazos caducados: deshacer quita el fijo
    CHECK(sc.Undo(&ch) && sc.Strokes().empty());
    CHECK(!sc.Undo(&ch));

    // borrar todo quita la tinta temporal sin poder recuperarla
    Scene s2;
    s2.Add(Line(0, 0, 1, 1), nullptr);
    s2.Add(Line(0, 0, 2, 2, 0, true), nullptr);
    s2.ClearAll(nullptr);
    CHECK(s2.Undo(nullptr));
    CHECK(s2.Strokes().size() == 1 && !s2.Strokes()[0].temporal);
    CHECK(s2.Undo(nullptr) && s2.Strokes().empty());  // deshace el trazo fijo
    CHECK(!s2.Undo(nullptr));

    // solo tinta temporal: borrar todo no deja nada que deshacer
    Scene s3;
    s3.Add(Line(0, 0, 2, 2, 0, true), nullptr);
    CHECK(s3.ClearAll(nullptr));
    CHECK(!s3.CanUndo());
}

static void Fade() {
    std::printf("reloj de la tinta temporal (reloj simulado)\n");
    InkFade f;
    f.Configure(2.5, 0.6);
    CHECK(f.At(0) == InkFade::Phase::Idle);
    CHECK(f.NextEventIn(0) < 0);
    f.StrokeStarted();
    CHECK(f.At(100) == InkFade::Phase::Drawing);  // dibujando no corre el reloj
    f.StrokeEnded(10);
    CHECK(f.At(11) == InkFade::Phase::Waiting);
    NEAR(f.NextEventIn(11), 1.5);
    NEAR(f.Opacity(12.4), 1);
    CHECK(f.At(12.8) == InkFade::Phase::Fading);
    NEAR(f.Opacity(12.8), 0.5);
    NEAR(f.NextEventIn(12.8), 0.3);
    CHECK(f.At(13.15) == InkFade::Phase::Done);
    NEAR(f.Opacity(13.2), 0);

    // un segundo trazo antes de que acabe reinicia la cuenta para todo el dibujo
    f.StrokeStarted();
    f.StrokeEnded(12.9);
    CHECK(f.At(13.5) == InkFade::Phase::Waiting);
    NEAR(f.Opacity(13.5), 1);
    CHECK(f.At(15.5) == InkFade::Phase::Fading);
    f.Reset();
    CHECK(f.At(15.5) == InkFade::Phase::Idle);

    // sin animaciones: fundido de 0 s
    InkFade g;
    g.Configure(2.5, 0);
    g.StrokeEnded(0);
    CHECK(g.At(2.49) == InkFade::Phase::Waiting);
    CHECK(g.At(2.5) == InkFade::Phase::Done);
}

static void SettingsText() {
    std::printf("ajustes y atajos\n");
    Settings s;
    s.Parse("# comentario\r\ngrosor = 5\ncolor=2\n\ntinta.segundos=2,5\nmal linea\nbarra.\\\\.\\DISPLAY1=10,20\nactivo=sí\n");
    CHECK(s.GetInt("grosor", 0) == 5);
    CHECK(s.GetInt("color", 0) == 2);
    CHECK(s.GetInt("no", 7) == 7);
    NEAR(s.GetDouble("tinta.segundos", 0), 2.5);
    CHECK(s.GetBool("activo", false));
    CHECK(s.Get("barra.\\\\.\\DISPLAY1") == "10,20");
    s.SetBool("x", true);
    s.SetInt("grosor", 9);
    Settings t;
    t.Parse(s.Serialize());
    CHECK(t.GetInt("grosor", 0) == 9 && t.GetBool("x", false));
    CHECK(t.GetInt("tinta.segundos", -1) == -1);  // no es entero

    HotkeySpec h;
    CHECK(ParseHotkey("Ctrl+Alt+D", &h) && h.ctrl && h.alt && !h.shift && h.key == "D");
    CHECK(ParseHotkey("ctrl + shift + f5", &h) && h.shift && h.key == "F5");
    CHECK(ParseHotkey("Ctrl+Mayús+K", &h) && h.shift && h.key == "K");
    CHECK(!ParseHotkey("D", &h));            // sin modificador
    CHECK(!ParseHotkey("Shift+D", &h));      // Mayús sola no basta
    CHECK(!ParseHotkey("Ctrl+Alt+F30", &h));
    CHECK(!ParseHotkey("Ctrl+Pepe+D", &h));
    CHECK(!ParseHotkey("Ctrl+Alt+", &h));
    ParseHotkey("Ctrl+Alt+D", &h);
    CHECK(FormatHotkey(h) == "Ctrl+Alt+D");
}

static void Bounds() {
    std::printf("zonas de repintado\n");
    Stroke s = Line(10, 10, 110, 10);
    s.width = 10;
    s.border = 3;
    Box b = StrokeBounds(s);
    CHECK(b.l <= 10 - 5 - 3 && b.r >= 110 + 5 + 3 && b.t <= 10 - 8);
    s.tool = Tool::Arrow;
    Box ba = StrokeBounds(s);
    CHECK(ba.t <= 10 - ArrowHeadLength(10) * 0.55f - 3);  // cabe la punta
    s.tool = Tool::Rect;
    s.pts = {{50, 60}, {10, 20}};
    Box br = StrokeBounds(s);
    CHECK(br.l <= 10 - 8 && br.b >= 60 + 8);
}

int main() {
    Geometry();
    Widths();
    Undo();
    Temporal();
    Fade();
    SettingsText();
    Bounds();
    std::printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
