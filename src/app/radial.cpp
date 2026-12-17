#include "app/radial.h"

#include <d2d1_1helper.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/bar.h"

namespace {

// Medidas en DIP.
constexpr float kOuter = 150, kMid = 76, kInner = 34, kPadding = 6;
constexpr float kPi = 3.14159265f;
const core::Tool kRing[Radial::kTools] = {
    core::Tool::Pen,  core::Tool::Highlighter, core::Tool::Arrow,  core::Tool::Rect,
    core::Tool::Ellipse, core::Tool::Line,     core::Tool::Number, core::Tool::Text,
    core::Tool::Eraser, core::Tool::Select,    core::Tool::Laser,  core::Tool::Censor};

// Sector de anillo entre dos radios y dos ángulos (radianes, 0 = derecha, sentido horario en pantalla).
Com<ID2D1PathGeometry> Sector(D2D1_POINT_2F c, float r0, float r1, float a0, float a1) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> s;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(s.put()))) return {};
    auto at = [&](float r, float a) { return D2D1::Point2F(c.x + r * std::cos(a), c.y + r * std::sin(a)); };
    s->BeginFigure(at(r0, a0), D2D1_FIGURE_BEGIN_FILLED);
    s->AddLine(at(r1, a0));
    s->AddArc(D2D1::ArcSegment(at(r1, a1), {r1, r1}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    s->AddLine(at(r0, a1));
    s->AddArc(D2D1::ArcSegment(at(r0, a0), {r0, r0}, 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    s->EndFigure(D2D1_FIGURE_END_CLOSED);
    s->Close();
    return g;
}

// Ángulo central de cada opción: empiezan arriba y siguen las agujas del reloj.
float ToolAngle(int i) { return -kPi / 2 + i * (2 * kPi / Radial::kTools); }
float ColorAngle(int i) { return -kPi / 2 + i * (2 * kPi / Radial::kColors); }

}  // namespace

core::Tool Radial::ToolAt(int i) { return kRing[i]; }

void Radial::Open(POINT center, bool gesture) {
    float s = 1;
    {
        // Escala del monitor donde se abre.
        UINT dpi = 96;
        HMONITOR m = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
        UINT dy;
        if (FAILED(GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &dpi, &dy))) dpi = 96;
        s = dpi / 96.f;
        dpi_ = dpi;
    }
    int size = (int)std::ceil((kOuter + kPadding) * 2 * s);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST), &mi);
    // Centrado en el cursor, salvo junto a los bordes, donde se desplaza para caber entero.
    int x = std::clamp((int)center.x - size / 2, (int)mi.rcMonitor.left, (int)mi.rcMonitor.right - size);
    int y = std::clamp((int)center.y - size / 2, (int)mi.rcMonitor.top, (int)mi.rcMonitor.bottom - size);
    if (!Exists() && !Create(x, y, size, size)) return;
    hover_ = -1;
    tracking_ = false;
    (void)gesture;
    SetBounds(x, y, size, size);
    Show(true);
}

void Radial::Close() {
    if (!Visible()) return;
    hover_ = -1;
    Show(false);
}

int Radial::HitTest(POINT screen) const {
    RECT b = Bounds();
    float s = Scale();
    float cx = (b.left + b.right) / 2.f, cy = (b.top + b.bottom) / 2.f;
    float dx = (screen.x - cx) / s, dy = (screen.y - cy) / s, r = std::hypot(dx, dy);
    if (r < kInner) return -2;
    if (r > kOuter + kPadding) return -1;
    float a = std::atan2(dy, dx) + kPi / 2;  // 0 arriba
    if (a < 0) a += 2 * kPi;
    if (r >= kMid) return (int)std::lround(a / (2 * kPi / kTools)) % kTools;
    return kTools + (int)std::lround(a / (2 * kPi / kColors)) % kColors;
}

POINT Radial::ItemCenter(int item) const {
    RECT b = Bounds();
    float s = Scale();
    float cx = (b.left + b.right) / 2.f, cy = (b.top + b.bottom) / 2.f;
    float r = item < kTools ? (kMid + kOuter) / 2 : (kInner + kMid) / 2;
    float a = item < kTools ? ToolAngle(item) : ColorAngle(item - kTools);
    return {(LONG)std::lround(cx + r * s * std::cos(a)), (LONG)std::lround(cy + r * s * std::sin(a))};
}

void Radial::HoverAt(POINT screen) {
    int h = HitTest(screen);
    if (h == -2) h = -1;
    if (h != hover_) {
        hover_ = h;
        Invalidate();
    }
}

bool Radial::ReleaseAt(POINT screen) {
    int h = HitTest(screen);
    if (h >= 0) {
        Pick(h);
        return true;
    }
    if (h == -1) Close();  // soltar fuera: se cierra sin elegir
    return false;          // soltar en el centro: se queda abierto para elegir con un clic
}

void Radial::Pick(int item) {
    Close();
    if (item < kTools) g_app.SetTool(kRing[item], false);
    else g_app.SetColor(item - kTools, false);
}

void Radial::Paint(ID2D1DeviceContext* dc, float w, float h) {
    D2D1_POINT_2F c = {w / 2, h / 2};
    dc->FillEllipse(D2D1::Ellipse(c, kOuter, kOuter), ui::Brush(dc, ui::kBg));
    dc->DrawEllipse(D2D1::Ellipse(c, kOuter, kOuter), ui::Brush(dc, ui::kLine), 1);
    dc->DrawEllipse(D2D1::Ellipse(c, kMid, kMid), ui::Brush(dc, ui::kLine), 1);
    const float half = kPi / kTools;
    for (int i = 0; i < kTools; ++i) {
        float a = ToolAngle(i);
        bool active = kRing[i] == g_app.Tool();
        if (hover_ == i || active) {
            auto g = Sector(c, kMid + 2, kOuter - 2, a - half + 0.02f, a + half - 0.02f);
            if (g) dc->FillGeometry(g.get(), ui::Brush(dc, active ? ui::kAccent : ui::kBgHover));
        }
        float r = (kMid + kOuter) / 2;
        D2D1_RECT_F ir = D2D1::RectF(c.x + r * std::cos(a) - 16, c.y + r * std::sin(a) - 16, c.x + r * std::cos(a) + 16,
                                     c.y + r * std::sin(a) + 16);
        DrawToolIcon(dc, kRing[i], ir, ui::kText);
    }
    for (int i = 0; i < kColors; ++i) {
        float a = ColorAngle(i), r = (kInner + kMid) / 2;
        D2D1_POINT_2F p = {c.x + r * std::cos(a), c.y + r * std::sin(a)};
        if (hover_ == kTools + i) dc->FillEllipse(D2D1::Ellipse(p, 16, 16), ui::Brush(dc, ui::kBgHover));
        if (i == g_app.ColorIndex()) dc->DrawEllipse(D2D1::Ellipse(p, 14, 14), ui::Brush(dc, ui::kText), 2);
        dc->FillEllipse(D2D1::Ellipse(p, 10, 10), ui::Brush(dc, g_app.Palette()[i]));
        dc->DrawEllipse(D2D1::Ellipse(p, 10, 10), ui::Brush(dc, 0x80FFFFFF), 1);
    }
    // Centro: soltar aquí deja el menú abierto; un clic lo cierra.
    dc->DrawLine({c.x - 6, c.y - 6}, {c.x + 6, c.y + 6}, ui::Brush(dc, ui::kMuted), 2);
    dc->DrawLine({c.x - 6, c.y + 6}, {c.x + 6, c.y - 6}, ui::Brush(dc, ui::kMuted), 2);
}

LRESULT Radial::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEMOVE: {
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&t);
        }
        POINT p;
        GetCursorPos(&p);
        HoverAt(p);
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            Invalidate();
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP: {
        POINT p;
        GetCursorPos(&p);
        int h = HitTest(p);
        if (h >= 0) Pick(h);
        else Close();
        return 0;
    }
    }
    return Panel::Proc(m, w, l);
}

// ---------------------------------------------------------------- marco del recorte

void CropFrame::SetRect(RECT r) {
    int w = std::max(1L, r.right - r.left), h = std::max(1L, r.bottom - r.top);
    if (!Exists() && !Create(r.left, r.top, w, h, true)) return;
    SetBounds(r.left, r.top, w, h);
    if (!Visible()) Show(true);
}

void CropFrame::Paint(ID2D1DeviceContext* dc, float w, float h) {
    D2D1_RECT_F r = D2D1::RectF(1, 1, w - 1, h - 1);
    dc->FillRectangle(r, ui::Brush(dc, 0x204C5BD4));
    dc->DrawRectangle(r, ui::Brush(dc, 0xE0000000), 2.5f);
    dc->DrawRectangle(r, ui::Brush(dc, 0xFFFFFFFF), 1);
}
