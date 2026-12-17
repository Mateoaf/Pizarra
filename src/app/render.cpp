#include "app/render.h"

#include <d2d1_1helper.h>
#include <dwrite.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <unordered_map>

#include "core/pressure.h"
#include "app/gfx.h"

using namespace core;
using D2D1::ColorF;

namespace {

struct Geo {
    Com<ID2D1Geometry> body;  // trazo, cuerpo de la flecha, rectángulo, elipse o contorno del texto
    Com<ID2D1Geometry> head;  // punta de flecha
    uint64_t shape = 0;       // huella de lo que da forma al trazo: si se mueve o se edita, se rehace
};

// Huella FNV-1a de la forma: puntos, grosor, texto... (el color no cuenta: no cambia la geometría).
uint64_t ShapeKey(const Stroke& s) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) {
        for (size_t i = 0; i < n; ++i) h = (h ^ ((const unsigned char*)p)[i]) * 1099511628211ull;
    };
    mix(s.pts.data(), s.pts.size() * sizeof(Pt));
    mix(&s.width, sizeof s.width);
    mix(s.pressure.data(), s.pressure.size() * sizeof(float));
    mix(&s.fontSize, sizeof s.fontSize);
    mix(&s.number, sizeof s.number);
    uint8_t flags = (uint8_t)s.tool | (s.rounded ? 0x40 : 0) | (s.mono ? 0x80 : 0);
    mix(&flags, 1);
    mix(s.text.data(), s.text.size() * sizeof(wchar_t));
    return h;
}
std::unordered_map<uint32_t, Geo> g_cache;
Com<ID2D1SolidColorBrush> g_brush;
Com<ID2D1StrokeStyle> g_round, g_dash;

D2D1_POINT_2F P(Pt p) { return {p.x, p.y}; }

ColorF Argb(uint32_t c, float alphaMul = 1.f) {
    return ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, ((c >> 24) & 255) / 255.f * alphaMul);
}

template <class T> Com<ID2D1Geometry> AsGeo(Com<T>& g) {
    Com<ID2D1Geometry> out;
    if (g) g.as(out);
    return out;
}

Com<ID2D1Geometry> Smooth(const std::vector<Pt>& pts) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (pts.empty() || FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    sink->BeginFigure(P(pts[0]), D2D1_FIGURE_BEGIN_HOLLOW);
    if (pts.size() == 1) {
        sink->AddLine({pts[0].x + 0.01f, pts[0].y});  // un punto: con extremos redondos se ve como un círculo
    } else {
        for (const Quad& q : SmoothPath(pts)) sink->AddQuadraticBezier({P(q.ctrl), P(q.end)});
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    return AsGeo(g);
}

Com<ID2D1Geometry> Polygon(std::initializer_list<Pt> pts) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    auto it = pts.begin();
    sink->BeginFigure(P(*it), D2D1_FIGURE_BEGIN_FILLED);
    for (++it; it != pts.end(); ++it) sink->AddLine(P(*it));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return AsGeo(g);
}

Com<ID2D1Geometry> PolygonV(const std::vector<Pt>& pts) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (pts.empty() || FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return {};
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);  // en las curvas cerradas el contorno se cruza: se rellena todo
    sink->BeginFigure(P(pts[0]), D2D1_FIGURE_BEGIN_FILLED);
    for (size_t i = 1; i < pts.size(); ++i) sink->AddLine(P(pts[i]));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return AsGeo(g);
}

Com<ID2D1Geometry> RectGeo(Box b, float radius) {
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
    return AsGeo(g);
}

// Cuerpo y punta de una flecha recta de `from` a `tip`.
void StraightArrow(Pt from, Pt tip, float width, Geo* g) {
    float headLen = ArrowHeadLength(width), len = Dist(from, tip);
    ArrowHead h = MakeArrowHead(from, tip, width);
    Pt end = len > headLen ? from + (tip - from) * ((len - headLen * 0.8f) / len) : from;
    g->body = Smooth({from, end});
    g->head = Polygon({h.tip, h.left, h.right});
}

// ---------------------------------------------------------------- texto

float FontPx(const Stroke& s) { return std::max(6.f, s.fontSize); }

Com<IDWriteTextLayout> Layout(const Stroke& s) {
    Com<IDWriteTextFormat> f;
    Com<IDWriteTextLayout> lay;
    const wchar_t* family = s.mono ? L"Consolas" : L"Segoe UI";
    if (FAILED(g_gfx.dw->CreateTextFormat(family, nullptr, s.mono ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                          DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, FontPx(s), L"",
                                          f.put())))
        return {};
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    // Una línea vacía al final también cuenta para medir y para el cursor.
    std::wstring t = s.text.empty() || s.text.back() == L'\n' ? s.text + L" " : s.text;
    if (FAILED(g_gfx.dw->CreateTextLayout(t.c_str(), (UINT32)t.size(), f.get(), 100000, 100000, lay.put()))) return {};
    return lay;
}

// Recoge el contorno de las letras como geometría, para pintar el borde de contraste alrededor.
class OutlineRenderer : public IDWriteTextRenderer {
public:
    explicit OutlineRenderer(std::vector<Com<ID2D1Geometry>>* out) : out_(out) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** p) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) || riid == __uuidof(IDWriteTextRenderer)) {
            *p = this;
            return S_OK;
        }
        *p = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }  // vive en la pila
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* d) override {
        *d = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override {
        *m = {1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* p) override {
        *p = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE, const DWRITE_GLYPH_RUN* run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION*, IUnknown*) override {
        Com<ID2D1PathGeometry> path;
        Com<ID2D1GeometrySink> sink;
        if (FAILED(g_gfx.d2f->CreatePathGeometry(path.put())) || FAILED(path->Open(sink.put()))) return S_OK;
        HRESULT hr = run->fontFace->GetGlyphRunOutline(run->fontEmSize, run->glyphIndices, run->glyphAdvances,
                                                       run->glyphOffsets, run->glyphCount, run->isSideways,
                                                       run->bidiLevel % 2, sink.get());
        sink->Close();
        if (FAILED(hr)) return S_OK;
        Com<ID2D1TransformedGeometry> moved;
        if (SUCCEEDED(g_gfx.d2f->CreateTransformedGeometry(path.get(), D2D1::Matrix3x2F::Translation(x, y), moved.put())))
            out_->push_back(AsGeo(moved));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override {
        return S_OK;
    }

private:
    std::vector<Com<ID2D1Geometry>>* out_;
};

Com<ID2D1Geometry> TextGeometry(const Stroke& s) {
    Com<IDWriteTextLayout> lay = Layout(s);
    if (!lay || s.text.empty()) return {};
    std::vector<Com<ID2D1Geometry>> parts;
    OutlineRenderer r(&parts);
    lay->Draw(nullptr, &r, s.pts[0].x, s.pts[0].y);
    if (parts.empty()) return {};
    std::vector<ID2D1Geometry*> raw;
    for (auto& p : parts) raw.push_back(p.get());
    Com<ID2D1GeometryGroup> group;
    if (FAILED(g_gfx.d2f->CreateGeometryGroup(D2D1_FILL_MODE_WINDING, raw.data(), (UINT32)raw.size(), group.put())))
        return {};
    return AsGeo(group);
}

Geo Build(const Stroke& s) {
    Geo g;
    if (s.pts.empty()) return g;
    switch (s.tool) {
    case Tool::Pen:
    case Tool::Highlighter:
        if (HasPressure(s)) {
            // Grosor variable: contorno cerrado que se rellena (como la punta de una flecha, borde incluido).
            std::vector<Pt> o = PressureOutline(s.pts, s.pressure, s.width);
            if (o.size() >= 3) g.head = PolygonV(o);
        } else {
            g.body = Smooth(s.pts);
        }
        break;
    case Tool::Line:
        g.body = Smooth({s.pts.front(), s.pts.back()});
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
            StraightArrow(s.pts.front(), tip, s.width, &g);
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
    case Tool::Ellipse: {
        Box b = Normalized(s.pts.front(), s.pts.back());
        if (b.r - b.l < 1 && b.b - b.t < 1) return g;
        Com<ID2D1EllipseGeometry> e;
        g_gfx.d2f->CreateEllipseGeometry(
            D2D1::Ellipse({(b.l + b.r) / 2, (b.t + b.b) / 2}, (b.r - b.l) / 2, (b.b - b.t) / 2), e.put());
        g.body = AsGeo(e);
        break;
    }
    case Tool::Number:
        if (s.pts.size() >= 2) {
            Pt c = s.pts[0], tip = s.pts.back();
            float d = Dist(c, tip), r = NumberRadius(s.width);
            if (d > r + ArrowHeadLength(s.width)) StraightArrow(c + (tip - c) * (r / d), tip, s.width, &g);
        }
        break;
    case Tool::Text:
        g.body = TextGeometry(s);
        break;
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
    if (!g_dash)
        g_gfx.d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                                                 D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10,
                                                                 D2D1_DASH_STYLE_DASH),
                                     nullptr, 0, g_dash.put());
}

void Paint(ID2D1DeviceContext* dc, const Geo& g, ColorF color, float width, float extra) {
    g_brush->SetColor(color);
    if (g.body) dc->DrawGeometry(g.body.get(), g_brush.get(), width + extra, g_round.get());
    if (g.head) {
        if (extra > 0) dc->DrawGeometry(g.head.get(), g_brush.get(), extra, g_round.get());
        dc->FillGeometry(g.head.get(), g_brush.get());
    }
}

void DrawNumber(ID2D1DeviceContext* dc, const Stroke& s, const Geo& g) {
    if (g.body) {  // la flecha va debajo del círculo
        if (s.border > 0) Paint(dc, g, Argb(ContrastColor(s.color)), s.width, 2 * s.border);
        Paint(dc, g, Argb(s.color), s.width, 0);
    }
    Pt c = s.pts[0];
    float r = NumberRadius(s.width);
    D2D1_ELLIPSE e = D2D1::Ellipse(P(c), r, r);
    g_brush->SetColor(Argb(ContrastColor(s.color)));
    dc->FillEllipse(D2D1::Ellipse(P(c), r + s.border, r + s.border), g_brush.get());
    g_brush->SetColor(Argb(s.color));
    dc->FillEllipse(e, g_brush.get());
    wchar_t digits[12];
    swprintf(digits, 12, L"%d", s.number);
    float size = r * (wcslen(digits) > 1 ? 0.95f : 1.2f);
    Com<IDWriteTextFormat> f;
    if (FAILED(g_gfx.dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                          DWRITE_FONT_STRETCH_NORMAL, size, L"", f.put())))
        return;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    g_brush->SetColor(Argb(ContrastColor(s.color) | 0xFF000000));
    dc->DrawText(digits, (UINT32)wcslen(digits), f.get(), D2D1::RectF(c.x - r, c.y - r * 1.08f, c.x + r, c.y + r * 0.92f),
                 g_brush.get());
}

void DrawText(ID2D1DeviceContext* dc, const Stroke& s, const Geo& g) {
    if (s.background) {
        float pad = FontPx(s) * 0.3f;
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
            D2D1::RectF(s.pts[0].x - pad, s.pts[0].y - pad * 0.6f, s.pts[0].x + s.textW + pad, s.pts[0].y + s.textH + pad * 0.6f),
            pad, pad);
        g_brush->SetColor(Argb((ContrastColor(s.color) & 0x00FFFFFF) | 0xF0000000));
        dc->FillRoundedRectangle(rr, g_brush.get());
    }
    if (!g.body) return;
    if (!s.background && s.border > 0) {
        g_brush->SetColor(Argb(ContrastColor(s.color)));
        dc->DrawGeometry(g.body.get(), g_brush.get(), 2 * s.border, g_round.get());
    }
    g_brush->SetColor(Argb(s.color));
    dc->FillGeometry(g.body.get(), g_brush.get());
}

void DrawCensor(ID2D1DeviceContext* dc, const Stroke& s) {
    Box b = CensorBox(s);
    if (b.Empty()) return;
    D2D1_RECT_F r = D2D1::RectF(b.l, b.t, b.r, b.b);
    // Sin suavizado: los bordes son píxeles enteros y completamente opacos.
    dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    g_brush->SetColor(Argb(kCensorBase));
    dc->FillRectangle(r, g_brush.get());
    dc->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
    g_brush->SetColor(Argb(kCensorStripe));
    const float step = 18;
    // Rayas fijas respecto al monitor: al mover la censura no «bailan».
    float k0 = std::floor((b.l + b.t) / step) * step, k1 = b.r + b.b;
    for (float k = k0; k <= k1; k += step) dc->DrawLine({k - b.t, b.t}, {k - b.b, b.b}, g_brush.get(), 6);
    dc->PopAxisAlignedClip();
    dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}

}  // namespace

uint32_t ContrastColor(uint32_t c) {
    float r = ((c >> 16) & 255) / 255.f, g = ((c >> 8) & 255) / 255.f, b = (c & 255) / 255.f;
    float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    return lum > 0.45f ? 0xE6111111 : 0xE6FFFFFF;  // borde oscuro para colores claros y al revés
}

Box CensorBox(const Stroke& s) {
    if (s.pts.size() < 2) return {};
    Box b = Normalized(s.pts.front(), s.pts.back());
    return {std::floor(b.l), std::floor(b.t), std::ceil(b.r), std::ceil(b.b)};
}

float TextSizeRef(int widthRef) { return 10.f + widthRef * 2.5f; }

void MeasureText(Stroke& s) {
    Com<IDWriteTextLayout> lay = Layout(s);
    DWRITE_TEXT_METRICS m{};
    if (lay) lay->GetMetrics(&m);
    s.textW = std::max(m.widthIncludingTrailingWhitespace, FontPx(s) * 0.3f);
    s.textH = std::max(m.height, FontPx(s) * 1.2f);
}

D2D1_RECT_F CaretRect(const Stroke& s, size_t caret) {
    Com<IDWriteTextLayout> lay = Layout(s);
    float x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS hm{};
    if (lay) lay->HitTestTextPosition((UINT32)caret, FALSE, &x, &y, &hm);
    float h = hm.height > 0 ? hm.height : FontPx(s) * 1.2f, w = std::max(2.f, FontPx(s) * 0.08f);
    return D2D1::RectF(s.pts[0].x + x - w / 2, s.pts[0].y + y, s.pts[0].x + x + w / 2, s.pts[0].y + y + h);
}

// Trazo en curso de lápiz o subrayador: solo los tramos que pasan cerca de la zona que se repinta, cada uno con
// unos puntos de margen para que el suavizado y los extremos redondos caigan fuera de ella. Sin esto, cada fotograma
// rehacía la geometría entera y el coste crecía con la longitud: un trazo largo daba tirones de hasta 0,1 s.
// Todos los tramos van en una sola geometría: el borde de contraste se pinta entero antes que el cuerpo.
Geo BuildNear(const Stroke& s, Box area, bool* partial) {
    const size_t n = s.pts.size();
    const float reach = MaxHalfWidth(s) + s.border + 2;
    const Box a = Inflate(area, 2 * reach + 4);
    std::vector<char> mark(n, 0);
    for (size_t i = 0; i + 1 < n; ++i) {
        Pt p = s.pts[i], q = s.pts[i + 1];
        Box seg{std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x) + 0.01f, std::max(p.y, q.y) + 0.01f};
        if (!Intersects(seg, a)) continue;
        for (size_t k = i >= 3 ? i - 3 : 0; k <= std::min(n - 1, i + 4); ++k) mark[k] = 1;
    }
    size_t marked = 0;
    for (char m : mark) marked += m;
    *partial = marked < n;
    if (!*partial) return Build(s);
    Geo geo;
    const bool pressure = HasPressure(s);
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> sink;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(sink.put()))) return geo;
    if (pressure) sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    for (size_t b = 0; b < n;) {
        if (!mark[b]) {
            ++b;
            continue;
        }
        size_t e = b;
        while (e + 1 < n && mark[e + 1]) ++e;
        std::vector<Pt> run(s.pts.begin() + b, s.pts.begin() + e + 1);
        if (pressure) {
            std::vector<float> pr(s.pressure.begin() + b, s.pressure.begin() + e + 1);
            std::vector<Pt> o = PressureOutline(run, pr, s.width);
            if (o.size() >= 3) {
                sink->BeginFigure(P(o[0]), D2D1_FIGURE_BEGIN_FILLED);
                for (size_t i = 1; i < o.size(); ++i) sink->AddLine(P(o[i]));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
        } else {
            sink->BeginFigure(P(run[0]), D2D1_FIGURE_BEGIN_HOLLOW);
            if (run.size() == 1) sink->AddLine({run[0].x + 0.01f, run[0].y});
            else
                for (const Quad& q : SmoothPath(run)) sink->AddQuadraticBezier({P(q.ctrl), P(q.end)});
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
        }
        b = e + 1;
    }
    if (FAILED(sink->Close())) return geo;
    (pressure ? geo.head : geo.body) = AsGeo(g);
    return geo;
}

void DrawStroke(ID2D1DeviceContext* dc, const Stroke& s, const Box* area) {
    if (s.pts.empty()) return;
    EnsureResources(dc);
    if (s.tool == Tool::Censor) {
        DrawCensor(dc, s);
        return;
    }
    Geo built;
    const Geo* g;
    if (s.id) {
        uint64_t key = ShapeKey(s);
        auto it = g_cache.find(s.id);
        if (it == g_cache.end() || it->second.shape != key) {
            Geo fresh = Build(s);
            fresh.shape = key;
            it = g_cache.insert_or_assign(s.id, std::move(fresh)).first;
        }
        g = &it->second;
    } else {
        // Trazo en curso: cambia en cada fotograma.
        bool partial = false;
        if (area && (s.tool == Tool::Pen || s.tool == Tool::Highlighter) && s.pts.size() > 16) built = BuildNear(s, *area, &partial);
        else built = Build(s);
        g = &built;
    }
    switch (s.tool) {
    case Tool::Highlighter: {
        // Opaco dentro de una capa translúcida: el trazo no se oscurece donde se cruza consigo mismo.
        Box b = StrokeBounds(s);
        D2D1_LAYER_PARAMETERS1 lp = D2D1::LayerParameters1(D2D1::RectF(b.l, b.t, b.r, b.b), nullptr,
                                                          D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 0.4f);
        dc->PushLayer(lp, nullptr);
        Paint(dc, *g, Argb(s.color), s.width, 0);
        dc->PopLayer();
        return;
    }
    case Tool::Number:
        DrawNumber(dc, s, *g);
        return;
    case Tool::Text:
        DrawText(dc, s, *g);
        return;
    default:
        if (s.border > 0) Paint(dc, *g, Argb(ContrastColor(s.color)), s.width, 2 * s.border);
        Paint(dc, *g, Argb(s.color), s.width, 0);
    }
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
    g_dash.reset();
    g_cache.clear();
}

// ---------------------------------------------------------------- láser, selección y recorte

Box LaserBounds(const std::vector<LaserPoint>& trail, float width) {
    std::vector<Pt> pts;
    for (const LaserPoint& l : trail) pts.push_back(l.p);
    return Inflate(Bounds(pts), width * 2.5f + 4);
}

void DrawLaser(ID2D1DeviceContext* dc, const std::vector<LaserPoint>& trail, double now, uint32_t color, float width) {
    if (trail.empty()) return;
    EnsureResources(dc);
    // Estela: tramos cada vez más finos y transparentes según su edad. Tres pasadas: halo, color y núcleo.
    struct Pass {
        float widthMul, alphaMul;
        bool white;
    } passes[] = {{3.2f, 0.28f, false}, {1.6f, 0.85f, false}, {0.6f, 0.95f, true}};
    for (const Pass& pass : passes) {
        for (size_t i = 1; i < trail.size(); ++i) {
            float life = (float)std::clamp(1.0 - (now - trail[i].t) / kLaserLife, 0.0, 1.0);
            if (life <= 0) continue;
            g_brush->SetColor(Argb(pass.white ? 0xFFFFFFFF : color, pass.alphaMul * life));
            dc->DrawLine(P(trail[i - 1].p), P(trail[i].p), g_brush.get(), width * pass.widthMul * (0.35f + 0.65f * life),
                         g_round.get());
        }
        g_brush->SetColor(Argb(pass.white ? 0xFFFFFFFF : color, pass.alphaMul));
        float r = width * pass.widthMul * 0.5f;
        dc->FillEllipse(D2D1::Ellipse(P(trail.back().p), r, r), g_brush.get());  // la punta, siempre viva
    }
}

void DrawSelectionFrame(ID2D1DeviceContext* dc, Box b, bool handles) {
    EnsureResources(dc);
    D2D1_RECT_F r = D2D1::RectF(b.l, b.t, b.r, b.b);
    g_brush->SetColor(ColorF(0, 0, 0, 0.8f));
    dc->DrawRectangle(r, g_brush.get(), 3);
    g_brush->SetColor(ColorF(1, 1, 1, 1));
    dc->DrawRectangle(r, g_brush.get(), 1.5f, g_dash.get());
    if (!handles) return;
    for (Pt c : {Pt{b.l, b.t}, Pt{b.r, b.t}, Pt{b.l, b.b}, Pt{b.r, b.b}}) {
        D2D1_RECT_F h = D2D1::RectF(c.x - 6, c.y - 6, c.x + 6, c.y + 6);
        g_brush->SetColor(ColorF(1, 1, 1, 1));
        dc->FillRectangle(h, g_brush.get());
        g_brush->SetColor(ColorF(0.1f, 0.1f, 0.1f, 1));
        dc->DrawRectangle(h, g_brush.get(), 1.5f);
    }
}

void DrawCropFrame(ID2D1DeviceContext* dc, Box b) {
    EnsureResources(dc);
    D2D1_RECT_F r = D2D1::RectF(b.l, b.t, b.r, b.b);
    g_brush->SetColor(ColorF(0.3f, 0.36f, 0.83f, 0.12f));
    dc->FillRectangle(r, g_brush.get());
    g_brush->SetColor(ColorF(0, 0, 0, 0.8f));
    dc->DrawRectangle(r, g_brush.get(), 3);
    g_brush->SetColor(ColorF(1, 1, 1, 1));
    dc->DrawRectangle(r, g_brush.get(), 1.5f, g_dash.get());
}
