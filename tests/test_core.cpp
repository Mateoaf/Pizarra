// Pruebas del núcleo, sin framework. Devuelve 0 si todo pasa.
#include <cmath>
#include <cstdio>
#include <string>

#include "core/keys.h"
#include "core/pressure.h"
#include "core/geom.h"
#include "core/ink.h"
#include "core/json.h"
#include "core/scene.h"
#include "core/session.h"
#include "core/settings.h"
#include "core/shapes.h"
#include "core/textedit.h"
#include "core/view.h"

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
    CHECK(ch.size() == 2 && ch[0].layer == LayerId::Temporal);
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


static Stroke Two(Tool t, float x0, float y0, float x1, float y1, int surface = 0) {
    Stroke s = Line(x0, y0, x1, y1, surface);
    s.tool = t;
    return s;
}

static void History() {
    std::printf("historial: varios, quitar, modificar, reemplazar\n");
    Scene sc;
    std::vector<Change> ch;
    auto ids = sc.AddMany({Line(0, 0, 10, 0), Line(0, 20, 10, 20)}, &ch);
    CHECK(ids.size() == 2 && sc.Strokes().size() == 2 && ch.size() == 2);
    CHECK(sc.Undo(nullptr) && sc.Strokes().empty());  // duplicar se deshace de una vez
    CHECK(sc.Redo(nullptr) && sc.Strokes().size() == 2);

    CHECK(sc.RemoveIds({ids[0], 999}, nullptr));
    CHECK(sc.Strokes().size() == 1 && !sc.Find(ids[0]));
    CHECK(!sc.RemoveIds({999}, nullptr));  // nada que quitar: sin historial nuevo
    CHECK(sc.Undo(nullptr) && sc.Find(ids[0]));

    Stroke moved = *sc.Find(ids[1]);
    MoveStroke(moved, {5, 7});
    moved.color = 0xFF00FF00;
    ch.clear();
    CHECK(sc.Modify({moved}, &ch));
    CHECK(ch.size() == 2);  // repinta donde estaba y donde está
    CHECK(sc.Find(ids[1])->pts[0].x == 5 && sc.Find(ids[1])->color == 0xFF00FF00);
    CHECK(sc.Undo(nullptr) && sc.Find(ids[1])->pts[0].x == 0 && sc.Find(ids[1])->color != 0xFF00FF00);
    CHECK(sc.Redo(nullptr) && sc.Find(ids[1])->pts[0].y == 27);

    uint32_t r = sc.Replace(ids[0], Two(Tool::Rect, 0, 0, 50, 50), nullptr);
    CHECK(r > ids[1] && !sc.Find(ids[0]) && sc.Find(r)->tool == Tool::Rect);
    CHECK(sc.Undo(nullptr) && sc.Find(ids[0]) && !sc.Find(r));  // vuelve el trazo original
    CHECK(sc.Redo(nullptr) && sc.Find(r));
    CHECK(sc.Replace(12345, Line(0, 0, 1, 1), nullptr) == 0);

    // arrastrar una selección: vista previa sin historial y una sola acción al soltar
    Scene d;
    uint32_t m = d.Add(Line(0, 0, 10, 0), nullptr);
    Stroke before = *d.Find(m), step = before;
    for (int i = 0; i < 5; ++i) {
        MoveStroke(step, {10, 0});
        d.Preview({step}, nullptr);
    }
    d.RecordModify({before});
    CHECK(d.Find(m)->pts[0].x == 50);
    CHECK(d.Undo(nullptr) && d.Find(m)->pts[0].x == 0);
    CHECK(d.Undo(nullptr) && d.Strokes().empty() && !d.CanUndo());  // solo dos acciones: añadir y mover

    // el borrador junta lo que borra en una acción
    Scene e;
    for (int i = 0; i < 3; ++i) e.Add(Line((float)i, 0, (float)i, 10), nullptr);
    std::vector<uint32_t> all;
    for (const Stroke& s : e.Strokes()) all.push_back(s.id);
    e.RemoveIds({all[0]}, nullptr);
    e.RemoveIds({all[2]}, nullptr);
    e.MergeLast(2);
    CHECK(e.Strokes().size() == 1);
    CHECK(e.Undo(nullptr) && e.Strokes().size() == 3);
    CHECK(e.Redo(nullptr) && e.Strokes().size() == 1);
    // añadir y quitar el mismo trazo en acciones juntadas se compensa
    Scene f;
    uint32_t x = f.Add(Line(0, 0, 1, 1), nullptr);
    f.RemoveIds({x}, nullptr);
    f.MergeLast(2);
    CHECK(f.Strokes().empty() && !f.CanUndo());  // no queda nada que deshacer
}

static void Censors() {
    std::printf("censura\n");
    Scene sc;
    std::vector<Change> ch;
    Stroke c = Two(Tool::Censor, 100, 100, 200, 150);
    c.temporal = true;  // aunque la tinta temporal esté activa, la censura no se desvanece
    uint32_t id = sc.Add(c, &ch);
    CHECK(!sc.Find(id)->temporal && ch[0].layer == LayerId::Censor);
    sc.Add(Line(0, 0, 10, 10), nullptr);
    sc.Add(Line(0, 0, 10, 10, 0, true), nullptr);
    sc.ExpireTemporal(nullptr);
    CHECK(sc.CountCensors() == 1);
    CHECK(sc.ClearAll(nullptr, false));
    CHECK(sc.Strokes().size() == 1 && sc.CountCensors() == 1);  // «Borrar todo» respeta la censura
    CHECK(!sc.ClearAll(nullptr, false));                        // solo queda censura: nada que borrar
    CHECK(sc.ClearAll(nullptr, true) && sc.Strokes().empty());  // confirmada, se quita también
    CHECK(sc.Undo(nullptr) && sc.CountCensors() == 1);
    CHECK(sc.HitTest(0, {150, 125}, 0) == id);  // dentro de la censura se toca
    CHECK(sc.HitTest(0, {150, 125}, 0, false) == 0);
    Box b = StrokeBounds(*sc.Find(id));
    CHECK(b.l <= 100 && b.r >= 200 && b.t <= 100 && b.b >= 150);
}

static void Numbers() {
    std::printf("numeración\n");
    Scene sc;
    auto num = [&](int surface) {
        Stroke s;
        s.tool = Tool::Number;
        s.surface = surface;
        s.number = sc.NextNumber(surface);
        s.pts = {{0, 0}};
        return sc.Add(s, nullptr);
    };
    CHECK(sc.NextNumber(0) == 1);
    num(0);
    uint32_t two = num(0);
    num(0);
    CHECK(sc.NextNumber(0) == 4);
    CHECK(sc.NextNumber(1) == 1);  // cada monitor cuenta aparte
    sc.RemoveIds({two}, nullptr);
    CHECK(sc.NextNumber(0) == 2);  // el hueco se reutiliza
    sc.Undo(nullptr);
    CHECK(sc.NextNumber(0) == 4);
    sc.Undo(nullptr);              // deshacer libera el último número
    CHECK(sc.NextNumber(0) == 3);
    Stroke n;
    n.tool = Tool::Number;
    n.width = 6;
    n.pts = {{100, 100}};
    float r = NumberRadius(6);
    CHECK(HitStroke(n, {100 + r - 1, 100}, 0) && !HitStroke(n, {100 + r + 12, 100}, 0));
    n.pts.push_back({300, 100});  // con flecha
    CHECK(HitStroke(n, {250, 101}, 0));
    CHECK(StrokeBounds(n).r >= 300);
}

static void Hits() {
    std::printf("tocar trazos (borrador y selección)\n");
    Stroke pen = Line(0, 0, 100, 0);
    pen.width = 10;
    pen.border = 2;
    CHECK(HitStroke(pen, {50, 6}, 0) && !HitStroke(pen, {50, 9}, 0) && HitStroke(pen, {50, 9}, 3));
    Stroke r = Two(Tool::Rect, 0, 0, 100, 100);
    r.width = 4;
    r.border = 0;
    CHECK(HitStroke(r, {1, 50}, 0) && !HitStroke(r, {50, 50}, 0) && !HitStroke(r, {-5, 50}, 0));
    Stroke e = Two(Tool::Ellipse, 0, 0, 200, 100);
    e.width = 4;
    e.border = 0;
    CHECK(HitStroke(e, {100, 1}, 0) && HitStroke(e, {199, 50}, 0) && !HitStroke(e, {100, 50}, 0) &&
          !HitStroke(e, {5, 5}, 0));
    Stroke t;
    t.tool = Tool::Text;
    t.pts = {{10, 10}};
    t.textW = 80;
    t.textH = 20;
    CHECK(HitStroke(t, {50, 20}, 0) && !HitStroke(t, {150, 20}, 0));

    Scene sc;
    uint32_t a = sc.Add(Line(0, 0, 100, 0), nullptr);
    uint32_t b = sc.Add(Line(50, -50, 50, 50), nullptr);
    CHECK(sc.HitTest(0, {50, 0}, 2) == b);  // el de más arriba
    CHECK(sc.HitTest(0, {10, 0}, 2) == a);
    CHECK(sc.HitTest(1, {10, 0}, 2) == 0);
    auto in = sc.InBox(0, {-20, -20, 120, 20});
    CHECK(in.size() == 1 && in[0] == a);

    Stroke txt = t;
    ScaleStroke(txt, {10, 10, 90, 30}, {10, 10, 170, 50});
    NEAR(txt.textW, 160);  // el texto escala sin deformarse
    Stroke sq = Two(Tool::Rect, 10, 10, 20, 20);
    ScaleStroke(sq, {10, 10, 20, 20}, {0, 0, 40, 20});
    NEAR(sq.pts[1].x, 40); NEAR(sq.pts[1].y, 20); NEAR(sq.pts[0].x, 0);
}

static void Snap() {
    std::printf("Mayús: ángulos y cuadrados\n");
    Pt p = SnapAngle({0, 0}, {100, 8});
    NEAR(p.y, 0); NEAR(p.x, std::hypot(100.f, 8.f));
    p = SnapAngle({0, 0}, {70, 60});
    NEAR(p.x, p.y);  // 45 grados
    p = SnapAngle({10, 10}, {12, -90});
    NEAR(p.x, 10); CHECK(p.y < 10);  // vertical hacia arriba
    p = SnapSquare({0, 0}, {50, -20});
    NEAR(p.x, 50); NEAR(p.y, -50);
    p = SnapSquare({0, 0}, {-10, 30});
    NEAR(p.x, -30); NEAR(p.y, 30);
}

static std::vector<Pt> Wobbly(std::vector<Pt> corners, bool close, float noise, float step = 4) {
    std::vector<Pt> out;
    if (close) corners.push_back(corners.front());
    unsigned seed = 7;
    auto rnd = [&] { seed = seed * 1103515245u + 12345u; return ((seed >> 16) % 1000) / 1000.f - 0.5f; };
    for (size_t i = 1; i < corners.size(); ++i) {
        Pt a = corners[i - 1], b = corners[i];
        int n = std::max(1, (int)(Dist(a, b) / step));
        for (int k = 0; k < n; ++k) {
            Pt q = a + (b - a) * ((float)k / n);
            out.push_back({q.x + rnd() * noise, q.y + rnd() * noise});
        }
    }
    out.push_back(corners.back());
    return out;
}

static std::vector<Pt> Oval(float cx, float cy, float rx, float ry, float noise, float turns = 1.0f) {
    std::vector<Pt> out;
    unsigned seed = 3;
    auto rnd = [&] { seed = seed * 1103515245u + 12345u; return ((seed >> 16) % 1000) / 1000.f - 0.5f; };
    for (int i = 0; i <= 120 * turns; ++i) {
        float a = i / 120.f * 6.2831853f;
        out.push_back({cx + (rx + rnd() * noise) * std::cos(a), cy + (ry + rnd() * noise) * std::sin(a)});
    }
    return out;
}

static void SmartShapes() {
    std::printf("forma inteligente\n");
    Shape s;
    CHECK(RecognizeShape(Wobbly({{0, 0}, {300, 40}}, false, 4), &s) && s.tool == Tool::Line);
    NEAR(s.a.x, Wobbly({{0, 0}, {300, 40}}, false, 4).front().x);
    CHECK(RecognizeShape(Wobbly({{0, 0}, {200, 0}, {200, 120}, {0, 120}}, true, 4), &s) && s.tool == Tool::Rect);
    CHECK(std::fabs(s.b.x - s.a.x - 200) < 6 && std::fabs(s.b.y - s.a.y - 120) < 6);
    CHECK(RecognizeShape(Oval(200, 200, 150, 80, 5), &s) && s.tool == Tool::Ellipse);
    CHECK(RecognizeShape(Oval(200, 200, 90, 90, 4, 1.05f), &s) && s.tool == Tool::Ellipse);  // se pasa un poco
    // flecha de un trazo: cuerpo y una barba que vuelve
    CHECK(RecognizeShape(Wobbly({{0, 0}, {300, 0}, {270, -25}}, false, 2), &s) && s.tool == Tool::Arrow);
    NEAR(s.a.x, Wobbly({{0, 0}, {300, 0}, {270, -25}}, false, 2).front().x);
    CHECK(std::fabs(s.b.x - 300) < 4);

    // lo que no debe convertirse
    CHECK(!RecognizeShape(Wobbly({{0, 0}, {10, 5}}, false, 1), &s));                     // muy corto
    CHECK(!RecognizeShape(Wobbly({{0, 0}, {100, 80}, {200, 0}, {300, 80}}, false, 2), &s));  // zigzag
    CHECK(!RecognizeShape(Oval(200, 200, 150, 80, 3, 0.6f), &s));                        // arco abierto
    CHECK(!RecognizeShape(Wobbly({{0, 0}, {200, 0}, {200, 120}}, false, 2), &s));        // esquina, no rectángulo
    std::vector<Pt> scribble;
    for (int i = 0; i < 200; ++i) scribble.push_back({(float)(i * 3 % 97), (float)(i * 7 % 53)});
    CHECK(!RecognizeShape(scribble, &s));
}

static void Editing() {
    std::printf("edición de texto\n");
    TextEdit t;
    t.Insert(std::wstring(L"hola mundo"));
    CHECK(t.Text() == L"hola mundo" && t.Caret() == 10);
    t.Backspace(true);
    CHECK(t.Text() == L"hola ");
    t.Insert(L'\r');
    t.Insert(std::wstring(L"adiós"));
    CHECK(t.Text() == L"hola \nadiós");
    t.Up();
    CHECK(t.Caret() == 5);  // columna 5 en una línea de 5
    t.Home();
    CHECK(t.Caret() == 0);
    t.Down();
    CHECK(t.Caret() == 6);
    t.End();
    t.Left();
    t.Delete();
    CHECK(t.Text() == L"hola \nadió");
    t.Insert(L'\x07');  // un control no escribe nada
    CHECK(t.Text() == L"hola \nadió");
    t.Insert(std::wstring(L"x\r\ny"));
    CHECK(t.Text() == L"hola \nadióx\ny");  // CRLF pegado cuenta una sola línea
    t.Home();
    t.Backspace();
    CHECK(t.Text() == L"hola \nadióxy" && t.Caret() == 11);
    TextEdit e;
    e.Backspace();
    e.Delete();
    e.Left();
    e.Up();
    CHECK(e.Text().empty() && e.Caret() == 0);
}


static void Pages() {
    std::printf("páginas\n");
    Scene sc;
    std::vector<Change> ch;
    sc.Add(Line(0, 0, 10, 10, 0), &ch);
    sc.Add(Line(0, 0, 10, 10, 1), &ch);
    sc.Add(Line(0, 0, 20, 20, 1), &ch);
    Stroke cz = Line(0, 0, 50, 50, 1);
    cz.tool = Tool::Censor;
    sc.Add(cz, &ch);
    sc.Add(Line(0, 0, 5, 5, 2, true), &ch);  // temporal en otra página
    ch.clear();
    // Borrar todo en la página 1: no toca las otras ni la tinta temporal ajena.
    CHECK(sc.ClearAll(&ch, true, 1));
    CHECK(sc.Strokes().size() == 2);
    CHECK(sc.HasStrokes(0) && !sc.HasStrokes(1) && sc.HasTemporal());
    for (const Change& c : ch) CHECK(c.surface == 1);
    CHECK(sc.Undo(&ch) && sc.Strokes().size() == 5);
    // Sin censuras: la censura de la página 1 se queda.
    CHECK(sc.ClearAll(nullptr, false, 1));
    CHECK(sc.CountCensors(1) == 1 && sc.CountCensors(0) == 0 && sc.CountCensors() == 1);
    CHECK(!sc.ClearAll(nullptr, true, 7));  // página vacía: nada que hacer
    CHECK(sc.MaxSurface() == 2);
    // Abrir una sesión: sustituye, guarda las censuras y se deshace en un paso.
    Scene s2;
    s2.Add(Line(0, 0, 1, 1), nullptr);
    Stroke c2 = Line(0, 0, 9, 9);
    c2.tool = Tool::Censor;
    s2.Add(c2, nullptr);
    std::vector<Stroke> loaded = {Line(1, 1, 2, 2, 0), Line(3, 3, 4, 4, 1)};
    loaded[0].temporal = true;
    s2.LoadStrokes(loaded, true, &ch);
    CHECK(s2.Strokes().size() == 3 && s2.CountCensors() == 1 && !s2.HasTemporal());
    CHECK(s2.Undo(nullptr) && s2.Strokes().size() == 2);
    CHECK(s2.Redo(nullptr) && s2.Strokes().size() == 3);
    Scene empty;
    CHECK(empty.MaxSurface() == -1);
}

static void Zoom() {
    std::printf("zoom\n");
    ZoomView v = FollowCursor({960, 600}, 2, 1920, 1200);
    NEAR(v.zoom, 2);
    NEAR(v.offset.x, 480); NEAR(v.offset.y, 300);
    Pt s = v.ToScreen({960, 600});  // el punto bajo el cursor se queda bajo el cursor
    NEAR(s.x, 960); NEAR(s.y, 600);
    Pt i = v.ToImage({0, 0});
    NEAR(i.x, 480); NEAR(i.y, 300);
    // En las esquinas se ve la esquina de la imagen.
    ZoomView c = FollowCursor({0, 0}, 4, 1920, 1200);
    NEAR(c.offset.x, 0); NEAR(c.offset.y, 0);
    ZoomView e = FollowCursor({1920, 1200}, 4, 1920, 1200);
    Pt br = e.ToScreen({1920, 1200});
    NEAR(br.x, 1920); NEAR(br.y, 1200);
    ZoomView out = FollowCursor({-500, 99999}, 2, 1920, 1200);  // cursor fuera: se recorta
    NEAR(out.offset.x, 0); NEAR(out.offset.y, 600);
    // Ida y vuelta.
    Pt q = v.ToImage(v.ToScreen({123.5f, 77}));
    NEAR(q.x, 123.5f); NEAR(q.y, 77);
    Box b = v.BoxToScreen(Box{500, 400, 600, 450});
    NEAR(b.l, 40); NEAR(b.t, 200); NEAR(b.r, 240); NEAR(b.b, 300);
    Box bi = v.BoxToImage(b);
    NEAR(bi.l, 500); NEAR(bi.b, 450);
    // Rueda.
    NEAR(StepZoom(2, 1), 2.5f);
    NEAR(StepZoom(2, -1), 1.6f);
    NEAR(StepZoom(1.25f, -1), 1);  // 1,0 justo
    NEAR(StepZoom(1.3f, -1), 1);   // 1,04: se redondea a 1
    NEAR(StepZoom(4, 3), 4);
    NEAR(StepZoom(1, -5), 1);
    NEAR(FollowCursor({0, 0}, 9, 10, 10).zoom, 4);
    // Centro de la animación de salida: escalar por 1/z alrededor de C devuelve la vista sin ampliar.
    Pt ctr;
    CHECK(ScaleCenterToIdentity(v, &ctr));
    Pt img = {300, 200};
    Pt zoomed = v.ToScreen(img);
    Pt back = ctr + (zoomed - ctr) * (1 / v.zoom);
    NEAR(back.x, img.x); NEAR(back.y, img.y);
    CHECK(!ScaleCenterToIdentity(FollowCursor({5, 5}, 1, 10, 10), &ctr));
    // Seguir sin saltos: sin desajuste es igual que FollowCursor.
    ZoomView f0 = FollowCursor({400, 300}, 2, 1920, 1200);
    ZoomView f1 = FollowCursorFrom(f0, {400, 300}, {700, 500}, 1920, 1200);
    ZoomView ref = FollowCursor({700, 500}, 2, 1920, 1200);
    NEAR(f1.offset.x, ref.offset.x); NEAR(f1.offset.y, ref.offset.y);
    // Con desajuste (la vista se quedó quieta mientras se dibujaba): no salta...
    ZoomView held = f0;  // el cursor se fue a 900 dibujando
    ZoomView g1 = FollowCursorFrom(held, {900, 300}, {901, 300}, 1920, 1200);
    CHECK(std::fabs(g1.offset.x - held.offset.x) < 1);
    // ...y al llegar al borde se ve el borde.
    ZoomView g2 = FollowCursorFrom(g1, {901, 300}, {1920, 300}, 1920, 1200);
    NEAR(g2.offset.x, 960);
    ZoomView g3 = FollowCursorFrom(held, {900, 300}, {0, 300}, 1920, 1200);
    NEAR(g3.offset.x, 0);
    // Cambiar la ampliación con la rueda deja quieto el punto bajo el cursor.
    ZoomView z1 = ZoomAt(f0, {400, 300}, 2.5f, 1920, 1200);
    Pt u0 = f0.ToImage({400, 300}), u1 = z1.ToImage({400, 300});
    NEAR(u0.x, u1.x); NEAR(u0.y, u1.y);
    NEAR(z1.zoom, 2.5f);
    ZoomView z2 = ZoomAt(z1, {400, 300}, 1, 1920, 1200);  // a 1: sin desplazamiento
    NEAR(z2.offset.x, 0); NEAR(z2.offset.y, 0);
    ZoomView z3 = ZoomAt(FollowCursor({1900, 1190}, 4, 1920, 1200), {1900, 1190}, 2, 1920, 1200);
    CHECK(z3.offset.x <= 960 + 1e-3f && z3.offset.y <= 600 + 1e-3f);  // dentro de los límites
    ZoomView cl = ClampView(ZoomView{2, {-50, 5000}}, 1920, 1200);
    NEAR(cl.offset.x, 0); NEAR(cl.offset.y, 600);
    // Reloj.
    CHECK(FormatClock(0) == L"0:00");
    CHECK(FormatClock(65) == L"1:05");
    CHECK(FormatClock(600) == L"10:00");
    CHECK(FormatClock(3725) == L"1:02:05");
    CHECK(FormatClock(-3) == L"0:00");
    CHECK(SecondsLeft(10, 0) == 10);
    CHECK(SecondsLeft(10, 0.2) == 10);
    CHECK(SecondsLeft(10, 9.01) == 1);
    CHECK(SecondsLeft(10, 10) == 0 && SecondsLeft(10, 11) == 0);
}

static void JsonText() {
    std::printf("json\n");
    Json root = Json::Object();
    root.Set("texto", Json::String("comillas \" barra \\ salto\nñandú € 𝄞 \x01"));
    root.Set("n", Json::Number(-12.5));
    root.Set("entero", Json::Number(42));
    root.Set("si", Json::Bool(true));
    Json arr = Json::Array();
    arr.Add(Json::Number(1));
    arr.Add(Json::Number(2.25));
    root.Set("lista", arr);
    root.Set("nulo", Json());
    std::string text = WriteJson(root);
    CHECK(text.find("42") != std::string::npos && text.find("42.") == std::string::npos);
    Json back;
    std::string err;
    CHECK(ParseJson(text, &back, &err));
    CHECK(back.StringOr("texto", "") == root.StringOr("texto", "x"));
    NEAR(back.NumberOr("n", 0), -12.5);
    CHECK(back.BoolOr("si", false));
    CHECK(back.Get("lista") && back.Get("lista")->arr.size() == 2);
    CHECK(back.Get("nulo") && back.Get("nulo")->type == Json::Type::Null);
    NEAR(back.NumberOr("falta", 7), 7);
    CHECK(back.StringOr("n", "def") == "def");  // de otro tipo: el valor por defecto
    // Escapes \u, incluido un par sustituto.
    CHECK(ParseJson("\"\\u00f1\\ud834\\udd1e\\n\"", &back, &err) && back.str == "\xC3\xB1\xF0\x9D\x84\x9E\n");
    CHECK(ParseJson("\xEF\xBB\xBF{\"a\":1}", &back, &err));  // BOM
    // Mal formados: se rechazan con un mensaje.
    const char* bad[] = {"", "{", "{\"a\":}", "[1,]", "{\"a\" 1}", "\"sin cerrar", "tru", "01x", "[1] 2",
                         "{\"a\":1,}", "\"\\q\"", "\"\\u12\"", "1e999", "\"a\nb\""};
    for (const char* b : bad) {
        err.clear();
        bool ok = ParseJson(b, &back, &err);
        CHECK(!ok && !err.empty());
        if (ok) std::printf("    aceptó: %s\n", b);
    }
    std::string deep(200, '[');
    CHECK(!ParseJson(deep, &back, &err));  // demasiado anidado, sin desbordar la pila
    // UTF-8 <-> UTF-16.
    std::wstring w = L"Árbol ñ € \U0001D11E";
    CHECK(FromUtf8(ToUtf8(w)) == w);
    CHECK(FromUtf8("a\xFF" "b") == L"a\xFFFD" L"b");
    CHECK(FromUtf8("\xC3") == L"\xFFFD");          // secuencia cortada
    CHECK(FromUtf8("\xC0\x80") == L"\xFFFD\xFFFD");  // forma demasiado larga
    CHECK(ToUtf8(std::wstring(1, (wchar_t)0xD800)) == "\xEF\xBF\xBD");  // mitad suelta
}

static void Sessions() {
    std::printf("sesiones\n");
    Session s;
    s.monitors = {{0, "\\\\.\\DISPLAY1", 1920, 1200}, {1, "\\\\.\\DISPLAY2", 1280, 720}};
    Stroke pen = Line(10, 20, 30.25f, 40, 0);
    pen.color = 0xFF30D158;
    pen.width = 7.5f;
    pen.rounded = true;
    Stroke txt;
    txt.tool = Tool::Text;
    txt.surface = 1;
    txt.text = L"Hola \"mundo\"\nñ €";
    txt.fontSize = 32;
    txt.mono = true;
    txt.background = true;
    txt.pts = {{100, 100}};
    Stroke num = Line(5, 5, 50, 50, 0);
    num.tool = Tool::Number;
    num.number = 3;
    Stroke cz = Line(0, 0, 300, 200, 0);
    cz.tool = Tool::Censor;
    Stroke tmp = Line(1, 1, 2, 2, 0, true);  // temporal: no se guarda
    s.screen = {pen, txt, num, cz, tmp};
    s.board = {Line(1, 2, 3, 4, 0), Line(5, 6, 7, 8, 2)};
    s.pages = 2;  // se corrige a 3 por el trazo de la página 2
    s.boardW = 1920;
    s.boardH = 1200;
    std::string text = SessionToJson(s);
    CHECK(text.find("Hola") != std::string::npos);
    Session r;
    std::string err;
    int skipped = -1;
    CHECK(SessionFromJson(text, &r, &err, &skipped));
    CHECK(skipped == 0);
    CHECK(r.monitors.size() == 2 && r.monitors[1].name == "\\\\.\\DISPLAY2" && r.monitors[1].w == 1280);
    CHECK(r.screen.size() == 4 && r.board.size() == 2 && r.pages == 3);
    CHECK(r.boardW == 1920 && r.boardH == 1200);
    if (r.screen.size() == 4) {
        const Stroke& a = r.screen[0];
        CHECK(a.tool == Tool::Pen && a.color == 0xFF30D158 && a.rounded && a.surface == 0);
        NEAR(a.width, 7.5f);
        NEAR(a.pts[1].x, 30.3f);  // se guarda con una décima
        const Stroke& t = r.screen[1];
        CHECK(t.tool == Tool::Text && t.text == txt.text && t.mono && t.background && t.surface == 1);
        NEAR(t.fontSize, 32);
        CHECK(t.pts.size() == 1);
        CHECK(r.screen[2].number == 3 && r.screen[3].tool == Tool::Censor);
    }
    // Tolerante con trazos sueltos dañados, estricto con el resto.
    std::string damaged = text;
    damaged.replace(damaged.find("\"lapiz\""), 7, "\"pincel\"");
    CHECK(SessionFromJson(damaged, &r, &err, &skipped) && skipped == 1 && r.screen.size() == 3);
    CHECK(!SessionFromJson("{\"formato\":\"otra-cosa\",\"version\":1}", &r, &err) && !err.empty());
    CHECK(!SessionFromJson("{\"formato\":\"pizarra-sesion\",\"version\":9}", &r, &err));
    CHECK(!SessionFromJson(text.substr(0, text.size() / 2), &r, &err));  // cortado a medias
    CHECK(!SessionFromJson("[]", &r, &err));
    const char* strokesBad =
        "{\"formato\":\"pizarra-sesion\",\"version\":1,\"monitores\":[{\"id\":0,\"nombre\":\"x\",\"ancho\":100,\"alto\":100}],"
        "\"pantalla\":[{\"monitor\":0,\"herramienta\":\"lapiz\",\"puntos\":[1,2,3]},"       // impares
        "{\"monitor\":0,\"herramienta\":\"lapiz\",\"puntos\":[1,2,\"a\",4]},"                 // no numérico
        "{\"monitor\":5,\"herramienta\":\"lapiz\",\"puntos\":[1,2,3,4]},"                     // monitor desconocido
        "{\"monitor\":0,\"herramienta\":\"borrador\",\"puntos\":[1,2,3,4]},"                  // no deja trazo
        "{\"monitor\":0,\"herramienta\":\"texto\",\"texto\":\"\",\"puntos\":[1,2]},"         // texto vacío
        "{\"monitor\":0,\"herramienta\":\"lapiz\",\"color\":\"rojo\",\"puntos\":[1,2,3,4]},"  // color raro
        "{\"monitor\":0,\"herramienta\":\"lapiz\",\"puntos\":[1,2,1e9,4]},"                   // fuera de rango
        "{\"monitor\":0,\"herramienta\":\"lapiz\",\"color\":\"#FF0000\",\"puntos\":[1,2,3,4]}]}";
    CHECK(SessionFromJson(strokesBad, &r, &err, &skipped));
    CHECK(skipped == 7 && r.screen.size() == 1 && r.screen[0].color == 0xFFFF0000 && r.pages == 1);
    // Monitores.
    std::vector<SessionMonitor> now = {{0, "\\\\.\\DISPLAY2", 1920, 1080}, {1, "\\\\.\\DISPLAY5", 2560, 1440}};
    CHECK(MatchMonitor({0, "\\\\.\\DISPLAY2", 1, 1}, 0, now) == 0);
    CHECK(MatchMonitor({0, "\\\\.\\DISPLAY9", 1, 1}, 1, now) == 1);  // por posición
    CHECK(MatchMonitor({0, "\\\\.\\DISPLAY9", 1, 1}, 4, now) == 0);  // el primero
    CHECK(MatchMonitor({0, "", 1, 1}, 0, {}) == -1);
    Stroke f = Line(0, 0, 1920, 1200);
    f.width = 10;
    FitStroke(f, 1920, 1200, 1280, 720);  // escala 0,6 y centrado en horizontal
    NEAR(f.pts[1].y, 720);
    NEAR(f.pts[0].x, (1280 - 1152) / 2.f);
    NEAR(f.width, 6);
    Stroke g = Line(3, 4, 5, 6);
    FitStroke(g, 100, 100, 100, 100);
    NEAR(g.pts[0].x, 3);
}

void Pressure() {
    NEAR(PressureFactor(0), 0.4f);
    NEAR(PressureFactor(0.5f), 1.f);
    NEAR(PressureFactor(1), 1.6f);
    NEAR(PressureFactor(3), 1.6f);  // fuera de rango: se recorta
    // Recta horizontal de 200 px apretando cada vez más: el contorno es estrecho al principio y ancho al final.
    Stroke st = Line(0, 100, 200, 100);
    st.pts.clear();
    for (int x = 0; x <= 200; x += 10) {
        st.pts.push_back({(float)x, 100});
        st.pressure.push_back(x / 200.f);
    }
    st.width = 10;
    CHECK(HasPressure(st));
    NEAR(MaxHalfWidth(st), 8.f);
    std::vector<Pt> o = PressureOutline(st.pts, st.pressure, st.width);
    CHECK(o.size() > 40);
    auto thickness = [&](float x) {  // alto del contorno cerca de x
        float lo = 1e9f, hi = -1e9f;
        for (Pt p : o)
            if (std::fabs(p.x - x) < 6) lo = std::min(lo, p.y), hi = std::max(hi, p.y);
        return hi - lo;
    };
    float thin = thickness(20), thick = thickness(180);
    CHECK(thin > 3 && thin < 7);     // ~0,5 de presión media al principio: entre 0,4 y 1
    CHECK(thick > 14 && thick < 17);  // casi 1,6 x 10 al final
    Box b = Bounds(o), sb = StrokeBounds(st);
    CHECK(b.l >= sb.l && b.r <= sb.r && b.t >= sb.t && b.b <= sb.b);  // se repinta todo lo que ocupa
    // Un punto: un círculo del grosor de su presión.
    std::vector<Pt> dot = PressureOutline({{50, 50}}, {1.f}, 10);
    Box db = Bounds(dot);
    CHECK(std::fabs((db.r - db.l) - 16) < 0.5f && std::fabs((db.b - db.t) - 16) < 0.5f);
    // Presión que no cuadra con los puntos, o en otra herramienta: sin presión.
    Stroke bad = st;
    bad.pressure.pop_back();
    CHECK(!HasPressure(bad) && PressureOutline(bad.pts, bad.pressure, 10).empty());
    Stroke hl = st;
    hl.tool = Tool::Highlighter;
    CHECK(!HasPressure(hl));
    // Sesiones: «presion» se guarda y se lee; si no cuadra, se descarta.
    Session s;
    s.monitors = {{0, "\\\\.\\DISPLAY1", 1920, 1080}};
    s.screen = {st};
    std::string text = SessionToJson(s);
    CHECK(text.find("\"presion\"") != std::string::npos);
    Session r;
    std::string err;
    CHECK(SessionFromJson(text, &r, &err) && r.screen.size() == 1 && HasPressure(r.screen[0]));
    if (r.screen.size() == 1 && r.screen[0].pressure.size() == st.pressure.size()) NEAR(r.screen[0].pressure[10], 0.5f);
    Session plain;
    plain.monitors = s.monitors;
    plain.screen = {Line(0, 0, 10, 10)};
    CHECK(SessionToJson(plain).find("presion") == std::string::npos);  // sin lápiz, el formato no cambia
    size_t at = text.find("\"presion\":[");
    if (at != std::string::npos) {
        std::string cut = text;
        cut.replace(at, 12, "\"presion\":[0.5,");  // un valor de más: no cuadra con los puntos
        CHECK(SessionFromJson(cut, &r, &err) && r.screen.size() == 1 && !HasPressure(r.screen[0]));
    }
}

void Shortcuts() {
    auto key = [](int vk, bool ctrl, bool alt, bool shift, bool win, bool altGr = false, wchar_t ch = 0) {
        KeyPress k;
        k.vk = vk, k.ctrl = ctrl, k.alt = alt, k.shift = shift, k.win = win, k.altGr = altGr, k.ch = ch;
        return k;
    };
    CHECK(ShortcutText(key('S', true, false, true, false), true) == L"Ctrl + Mayús + S");
    CHECK(ShortcutText(key('S', true, false, true, false), false) == L"Ctrl + Shift + S");
    CHECK(ShortcutText(key(0x09, false, true, false, false), true) == L"Alt + Tab");
    CHECK(ShortcutText(key('D', false, false, false, true), true) == L"Win + D");
    CHECK(ShortcutText(key(0x25, true, false, true, false), true) == L"Ctrl + Mayús + ←");
    CHECK(ShortcutText(key(0x74, true, false, false, false), true) == L"Ctrl + F5");
    CHECK(ShortcutText(key(0xBB, true, false, false, false, false, L'+'), true) == L"Ctrl + +");
    CHECK(ShortcutText(key(0xC0, true, false, false, false, false, L'ñ'), true) == L"Ctrl + Ñ");
    // Nunca texto normal: letras solas, Mayús + letra, F-teclas o Intro sin Ctrl/Alt/Win.
    CHECK(ShortcutText(key('A', false, false, false, false), true).empty());
    CHECK(ShortcutText(key('A', false, false, true, false), true).empty());
    CHECK(ShortcutText(key(0x0D, false, false, false, false), true).empty());
    CHECK(ShortcutText(key(0x74, false, false, true, false), true).empty());
    CHECK(ShortcutText(key('7', false, false, true, false), true).empty());
    // AltGr (Ctrl + Alt derecho en el teclado español) escribe caracteres: @, €, #...
    CHECK(ShortcutText(key('2', true, true, false, false, true), true).empty());
    CHECK(ShortcutText(key('E', true, true, false, false, true), true).empty());
    // Solo modificadores, o teclas sin nombre: nada.
    CHECK(ShortcutText(key(0x11, true, false, false, false), true).empty());
    CHECK(ShortcutText(key(0xA4, false, true, false, false), true).empty());
    CHECK(ShortcutText(key(0x5B, false, false, false, true), true).empty());
    CHECK(ShortcutText(key(0xFF, true, false, false, false), true).empty());
    CHECK(ShortcutText(key(0xE5, true, false, false, false), true).empty());
}

int main() {
    Geometry();
    Widths();
    Undo();
    Temporal();
    Fade();
    SettingsText();
    Bounds();
    History();
    Censors();
    Numbers();
    Hits();
    Snap();
    SmartShapes();
    Editing();
    Pages();
    Zoom();
    JsonText();
    Sessions();
    Shortcuts();
    Pressure();
    std::printf("%d comprobaciones, %d fallos\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
