#include "app/render.h"

#include <d2d1_1helper.h>

#include <algorithm>
#include <unordered_map>

#include "app/gfx.h"

using namespace core;
using D2D1::ColorF;

namespace {

struct Geo {
    Com<ID2D1PathGeometry> body;  // trazo, cuerpo de la flecha o rectángulo
    Com<ID2D1PathGeometry> head;  // punta de flecha
};
std::unordered_map<uint32_t, Geo> g_cache;
Com<ID2D1SolidColorBrush> g_brush;
Com<ID2D1StrokeStyle> g_round;

D2D1_POINT_2F P(Pt p) { return {p.x, p.y}; }

ColorF Argb(uint32_t c, float alphaMul = 1.f) {
    return ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, ((c >> 24) & 255) / 255.f * alphaMul);
}

Com<ID2D1PathGeometry> Smooth(const std::vector<Pt>& pts) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    sink->BeginFigure(P(pts[0]), D2D1_FIGURE_BEGIN_HOLLOW);
    if (pts.size() == 1) {
        sink->AddLine({pts[0].x + 0.01f, pts[0].y});  // un punto: con extremos redondos se ve como un círculo
    } else {
        for (const Quad& q : SmoothPath(pts)) sink->AddQuadraticBezier({P(q.ctrl), P(q.end)});
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    return g;
}

Com<ID2D1PathGeometry> Polygon(std::initializer_list<Pt> pts) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    auto it = pts.begin();
    sink->BeginFigure(P(*it), D2D1_FIGURE_BEGIN_FILLED);
    for (++it; it != pts.end(); ++it) sink->AddLine(P(*it));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return g;
}

Com<ID2D1PathGeometry> RectGeo(Box b, float radius) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    if (radius <= 0) {
        sink->BeginFigure({b.l, b.t}, D2D1_FIGURE_BEGIN_HOLLOW);
        D2D1_POINT_2F p[] = {{b.r, b.t}, {b.r, b.b}, {b.l, b.b}};
        sink->AddLines(p, 3);
    } else {
        float r = radius;
        sink->BeginFigure({b.l + r, b.t}, D2D1_FIGURE_BEGIN_HOLLOW);
        auto arc = [&](float x, float y) {
            sink->AddArc(D2D1::ArcSegment({x, y}, {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        };
        sink->AddLine({b.r - r, b.t});
        arc(b.r, b.t + r);
        sink->AddLine({b.r, b.b - r});
        arc(b.r - r, b.b);
        sink->AddLine({b.l + r, b.b});
        arc(b.l, b.b - r);
        sink->AddLine({b.l, b.t + r});
        arc(b.l + r, b.t);
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return g;
}

Geo Build(const Stroke& s) {
    Geo g;
    if (s.pts.empty()) return g;
    switch (s.tool) {
    case Tool::Pen:
    case Tool::Highlighter:
        g.body = Smooth(s.pts);
        break;
    case Tool::Arrow: {
        Pt tip = s.pts.back();
        float headLen = ArrowHeadLength(s.width);
        if (Dist(s.pts.front(), tip) < 2) return g;
        if (IsCurved(s.pts)) {
            // la punta sigue la dirección final del trazo
            ArrowHead h = MakeArrowHead(PointFromEnd(s.pts, headLen * 1.5f), tip, s.width);
            g.body = Smooth(TrimEnd(s.pts, headLen * 0.8f));
            g.head = Polygon({h.tip, h.left, h.right});
        } else {
            ArrowHead h = MakeArrowHead(s.pts.front(), tip, s.width);
            float len = Dist(s.pts.front(), tip);
            Pt end = len > headLen ? s.pts.front() + (tip - s.pts.front()) * ((len - headLen * 0.8f) / len) : s.pts.front();
            g.body = Smooth({s.pts.front(), end});
            g.head = Polygon({h.tip, h.left, h.right});
        }
        break;
    }
    case Tool::Rect: {
        Box b = Normalized(s.pts.front(), s.pts.back());
        if (b.r - b.l < 1 && b.b - b.t < 1) return g;
        float side = std::min(b.r - b.l, b.b - b.t);
        g.body = RectGeo(b, s.rounded ? std::min(s.width * 2 + 6, side / 4) : 0);
        break;
    }
    default:
        break;
    }
    return g;
}

void EnsureResources(ID2D1DeviceContext* dc) {
    if (!g_brush) dc->CreateSolidColorBrush(ColorF(0, 0, 0), g_brush.put());
    if (!g_round)
        g_gfx.d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                 D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                     nullptr, 0, g_round.put());
}

void Paint(ID2D1DeviceContext* dc, const Geo& g, ColorF color, float width, float extra) {
    g_brush->SetColor(color);
    if (g.body) dc->DrawGeometry(g.body.get(), g_brush.get(), width + extra, g_round.get());
    if (g.head) {
        if (extra > 0) dc->DrawGeometry(g.head.get(), g_brush.get(), extra, g_round.get());
        dc->FillGeometry(g.head.get(), g_brush.get());
    }
}

}  // namespace

uint32_t ContrastColor(uint32_t c) {
    float r = ((c >> 16) & 255) / 255.f, g = ((c >> 8) & 255) / 255.f, b = (c & 255) / 255.f;
    float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    return lum > 0.45f ? 0xE6111111 : 0xE6FFFFFF;  // borde oscuro para colores claros y al revés
}

void DrawStroke(ID2D1DeviceContext* dc, const Stroke& s) {
    if (s.pts.empty()) return;
    EnsureResources(dc);
    Geo built;
    const Geo* g;
    if (s.id) {
        auto it = g_cache.find(s.id);
        if (it == g_cache.end()) it = g_cache.emplace(s.id, Build(s)).first;
        g = &it->second;
    } else {
        built = Build(s);  // trazo en curso: cambia en cada fotograma
        g = &built;
    }
    if (s.tool == Tool::Highlighter) {
        // Opaco dentro de una capa translúcida: el trazo no se oscurece donde se cruza consigo mismo.
        Box b = StrokeBounds(s);
        D2D1_LAYER_PARAMETERS1 lp = D2D1::LayerParameters1(D2D1::RectF(b.l, b.t, b.r, b.b), nullptr,
                                                          D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                          D2D1::IdentityMatrix(), 0.4f);
        dc->PushLayer(lp, nullptr);
        Paint(dc, *g, Argb(s.color), s.width, 0);
        dc->PopLayer();
        return;
    }
    if (s.border > 0) Paint(dc, *g, Argb(ContrastColor(s.color)), s.width, 2 * s.border);
    Paint(dc, *g, Argb(s.color), s.width, 0);
}

void KeepGeometryOf(const std::vector<Stroke>& strokes) {
    // Las geometrías de lo deshecho se quedan por si se rehace; se podan cuando sobran muchas.
    if (g_cache.size() <= strokes.size() + 32) return;
    std::unordered_map<uint32_t, Geo> kept;
    for (const Stroke& s : strokes) {
        auto it = g_cache.find(s.id);
        if (it != g_cache.end()) kept.emplace(s.id, std::move(it->second));
    }
    g_cache.swap(kept);
}

void ReleaseRenderResources() {
    g_brush.reset();
    g_round.reset();
    g_cache.clear();
}
