#include "app/bar.h"

#include <d2d1_1helper.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "app/app.h"
#include "app/text.h"

using D2D1::RectF;

namespace {

D2D1_SIZE_F MeasureText(const std::wstring& s, float maxWidth, float size) {
    Com<IDWriteTextLayout> lay;
    IDWriteTextFormat* f = ui::Font(size);
    if (!f || FAILED(g_gfx.dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, maxWidth, 10000, lay.put())))
        return {maxWidth, size * 1.4f};
    DWRITE_TEXT_METRICS m;
    lay->GetMetrics(&m);
    return {m.widthIncludingTrailingWhitespace, m.height};
}

int Px(float dip, float scale) { return (int)std::ceil(dip * scale); }

RECT WorkAreaOf(HWND h) {
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    return mi.rcWork;
}

// Coloca un panel de tamaño w x h junto a `anchor`: debajo si cabe, si no encima.
POINT PlaceNear(RECT anchor, int w, int h, int gap, bool alignRight, HWND ref) {
    RECT work = WorkAreaOf(ref);
    int x = alignRight ? anchor.right - w : (anchor.left + anchor.right - w) / 2;
    int y = anchor.bottom + gap;
    if (y + h > work.bottom) y = anchor.top - gap - h;
    x = std::clamp(x, (int)work.left, std::max((int)work.left, (int)work.right - w));
    y = std::clamp(y, (int)work.top, std::max((int)work.top, (int)work.bottom - h));
    return {x, y};
}

Com<ID2D1StrokeStyle> g_roundStyle;

ID2D1StrokeStyle* Round() {
    if (!g_roundStyle)
        g_gfx.d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                 D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                     nullptr, 0, g_roundStyle.put());
    return g_roundStyle.get();
}

void Poly(ID2D1DeviceContext* dc, std::initializer_list<D2D1_POINT_2F> pts, uint32_t col, float width, bool closed = false) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> s;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(s.put()))) return;
    auto it = pts.begin();
    s->BeginFigure(*it, D2D1_FIGURE_BEGIN_HOLLOW);
    for (++it; it != pts.end(); ++it) s->AddLine(*it);
    s->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    s->Close();
    dc->DrawGeometry(g.get(), ui::Brush(dc, col), width, Round());
}

void Curve(ID2D1DeviceContext* dc, D2D1_POINT_2F a, D2D1_POINT_2F ctrl, D2D1_POINT_2F b, uint32_t col, float width) {
    Com<ID2D1PathGeometry> g;
    Com<ID2D1GeometrySink> s;
    if (FAILED(g_gfx.d2f->CreatePathGeometry(g.put())) || FAILED(g->Open(s.put()))) return;
    s->BeginFigure(a, D2D1_FIGURE_BEGIN_HOLLOW);
    s->AddQuadraticBezier({ctrl, b});
    s->EndFigure(D2D1_FIGURE_END_OPEN);
    s->Close();
    dc->DrawGeometry(g.get(), ui::Brush(dc, col), width, Round());
}

void Dot(ID2D1DeviceContext* dc, float x, float y, float r, uint32_t col) {
    dc->FillEllipse(D2D1::Ellipse({x, y}, r, r), ui::Brush(dc, col));
}

void Icon(ID2D1DeviceContext* dc, Cmd c, D2D1_RECT_F r, uint32_t col) {
    float x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
    switch (c) {
    case Cmd::Grip:
        for (float dx : {-2.5f, 2.5f})
            for (float dy : {-5.f, 0.f, 5.f}) Dot(dc, x + dx, y + dy, 1.3f, ui::kMuted);
        break;
    case Cmd::Mode:
    case Cmd::Expand:
        Poly(dc, {{x - 5, y + 5}, {x + 5, y - 5}}, col, 3.6f);
        Poly(dc, {{x - 6.5f, y + 6.5f}, {x - 8, y + 8}}, col, 1.6f);
        break;
    case Cmd::Pen:
        Poly(dc, {{x - 9, y + 4}, {x - 5, y - 4}, {x - 1, y + 4}, {x + 3, y - 4}, {x + 8, y + 2}}, col, 2.f);
        break;
    case Cmd::Highlighter:
        dc->FillRoundedRectangle(D2D1::RoundedRect(RectF(x - 9, y - 4, x + 9, y + 4), 2, 2),
                                 ui::Brush(dc, (g_app.Color() & 0x00FFFFFF) | 0x99000000));
        break;
    case Cmd::Arrow:
        Poly(dc, {{x - 7, y + 7}, {x + 6, y - 6}}, col, 2.f);
        Poly(dc, {{x + 7, y}, {x + 7, y - 7}, {x, y - 7}}, col, 2.f);
        break;
    case Cmd::Rect: {
        D2D1_RECT_F rr = RectF(x - 8, y - 6, x + 8, y + 6);
        float rad = g_app.Rounded() ? 3.5f : 0.f;
        dc->DrawRoundedRectangle(D2D1::RoundedRect(rr, rad, rad), ui::Brush(dc, col), 2.f);
        break;
    }
    case Cmd::Thinner:
        Poly(dc, {{x - 5, y}, {x + 5, y}}, col, 2.f);
        break;
    case Cmd::Thicker:
        Poly(dc, {{x - 5, y}, {x + 5, y}}, col, 2.f);
        Poly(dc, {{x, y - 5}, {x, y + 5}}, col, 2.f);
        break;
    case Cmd::WidthPreview: {
        float d = 3.f + g_app.WidthRef() * 1.1f;
        Dot(dc, x, y, d / 2 + 1.2f, 0xFF000000);
        Dot(dc, x, y, d / 2, g_app.Color());
        break;
    }
    case Cmd::Temporal:
        dc->DrawEllipse(D2D1::Ellipse({x, y}, 8, 8), ui::Brush(dc, col), 1.8f);
        Poly(dc, {{x, y - 5}, {x, y}, {x + 4, y + 2}}, col, 1.8f);
        break;
    case Cmd::Undo:
    case Cmd::Redo: {
        float s = c == Cmd::Undo ? 1.f : -1.f;
        Curve(dc, {x + 7 * s, y + 7}, {x + 7 * s, y - 5}, {x - 5 * s, y - 4}, col, 2.f);
        Poly(dc, {{x - 1 * s, y - 8}, {x - 5 * s, y - 4}, {x - 1 * s, y}}, col, 2.f);
        break;
    }
    case Cmd::Clear:
        Poly(dc, {{x - 8, y - 5}, {x + 8, y - 5}}, col, 1.8f);
        Poly(dc, {{x - 3, y - 5}, {x - 3, y - 8}, {x + 3, y - 8}, {x + 3, y - 5}}, col, 1.6f);
        Poly(dc, {{x - 6, y - 5}, {x - 5, y + 8}, {x + 5, y + 8}, {x + 6, y - 5}}, col, 1.8f);
        Poly(dc, {{x - 2, y - 2}, {x - 2, y + 5}}, col, 1.4f);
        Poly(dc, {{x + 2, y - 2}, {x + 2, y + 5}}, col, 1.4f);
        break;
    case Cmd::Copy:
        dc->DrawRoundedRectangle(D2D1::RoundedRect(RectF(x - 7, y - 7, x + 3, y + 4), 2, 2), ui::Brush(dc, col), 1.6f);
        dc->FillRoundedRectangle(D2D1::RoundedRect(RectF(x - 3, y - 3, x + 8, y + 8), 2, 2), ui::Brush(dc, ui::kBg));
        dc->DrawRoundedRectangle(D2D1::RoundedRect(RectF(x - 3, y - 3, x + 8, y + 8), 2, 2), ui::Brush(dc, col), 1.6f);
        break;
    case Cmd::More:
        for (float dx : {-6.f, 0.f, 6.f}) Dot(dc, x + dx, y, 1.9f, col);
        break;
    case Cmd::Collapse:
        Poly(dc, {{x - 5, y - 2}, {x, y + 3}, {x + 5, y - 2}}, col, 2.f);
        break;
    default:
        break;
    }
}

bool IsColor(Cmd c) { return c >= Cmd::Color0 && c <= Cmd::Color5; }
bool IsExtra(Cmd c) { return c >= Cmd::ToolExtra0 && c <= Cmd::ToolExtra8; }

}  // namespace

const core::Tool kExtraTools[9] = {core::Tool::Number, core::Tool::Focus,  core::Tool::Ellipse,
                                   core::Tool::Line,   core::Tool::Text,   core::Tool::Eraser,
                                   core::Tool::Select, core::Tool::Laser,  core::Tool::Censor};

void DrawToolIcon(ID2D1DeviceContext* dc, core::Tool t, D2D1_RECT_F r, uint32_t col) {
    float x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
    using core::Tool;
    switch (t) {
    case Tool::Pen: Icon(dc, Cmd::Pen, r, col); break;
    case Tool::Highlighter: Icon(dc, Cmd::Highlighter, r, col); break;
    case Tool::Arrow: Icon(dc, Cmd::Arrow, r, col); break;
    case Tool::Rect: Icon(dc, Cmd::Rect, r, col); break;
    case Tool::Number:
        dc->DrawEllipse(D2D1::Ellipse({x, y}, 8, 8), ui::Brush(dc, col), 1.8f);
        Poly(dc, {{x - 2, y - 3}, {x + 0.5f, y - 5}, {x + 0.5f, y + 5}}, col, 1.8f);
        break;
    case Tool::Focus:
        dc->DrawEllipse(D2D1::Ellipse({x, y}, 8.5f, 8.5f), ui::Brush(dc, col), 1.6f);
        dc->FillEllipse(D2D1::Ellipse({x, y}, 4, 4), ui::Brush(dc, col));
        for (float a : {0.f, 1.5708f, 3.1416f, 4.7124f})
            Poly(dc, {{x + 9.5f * std::cos(a), y + 9.5f * std::sin(a)}, {x + 11.5f * std::cos(a), y + 11.5f * std::sin(a)}},
                 col, 1.6f);
        break;
    case Tool::Ellipse:
        dc->DrawEllipse(D2D1::Ellipse({x, y}, 9, 6.5f), ui::Brush(dc, col), 2.f);
        break;
    case Tool::Line:
        Poly(dc, {{x - 8, y + 6}, {x + 8, y - 6}}, col, 2.f);
        break;
    case Tool::Text:
        Poly(dc, {{x - 7, y - 7}, {x + 7, y - 7}}, col, 2.2f);
        Poly(dc, {{x, y - 7}, {x, y + 8}}, col, 2.2f);
        break;
    case Tool::Eraser:
        Poly(dc, {{x - 9, y + 3}, {x - 2, y - 6}, {x + 6, y}, {x - 1, y + 8}}, col, 1.8f, true);
        Poly(dc, {{x - 5.5f, y - 1.5f}, {x + 2.5f, y + 4.5f}}, col, 1.4f);
        Poly(dc, {{x + 1, y + 8}, {x + 9, y + 8}}, col, 1.4f);
        break;
    case Tool::Select:
        Poly(dc, {{x - 6, y - 8}, {x - 6, y + 6}, {x - 2.5f, y + 2.5f}, {x + 0.5f, y + 8.5f}, {x + 3, y + 7.5f},
                  {x, y + 1.5f}, {x + 5, y + 1.5f}},
             col, 1.6f, true);
        break;
    case Tool::Laser:
        dc->FillEllipse(D2D1::Ellipse({x + 3, y - 3}, 6, 6), ui::Brush(dc, (g_app.Color() & 0x00FFFFFF) | 0x50000000));
        Dot(dc, x + 3, y - 3, 3, g_app.Color());
        Poly(dc, {{x - 9, y + 9}, {x - 2, y + 2}}, col, 1.6f);
        break;
    case Tool::Censor: {
        D2D1_RECT_F rr = RectF(x - 9, y - 6, x + 9, y + 6);
        dc->FillRectangle(rr, ui::Brush(dc, 0xFF0E0F10));
        dc->DrawRectangle(rr, ui::Brush(dc, col), 1.4f);
        for (float k : {-6.f, 0.f, 6.f}) Poly(dc, {{x + k - 3, y + 5}, {x + k + 3, y - 5}}, 0xFF5A5D63, 1.6f);
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------- ayuda emergente

void Tooltip::ShowAt(const std::wstring& text, RECT anchor, float scale) {
    text_ = text;
    D2D1_SIZE_F ts = MeasureText(text, 360, 13);
    int w = Px(ts.width + 20, scale), h = Px(ts.height + 12, scale);
    if (!Exists() && !Create(0, 0, w, h)) return;
    POINT p = PlaceNear(anchor, w, h, Px(6, scale), false, hwnd_);
    SetBounds(p.x, p.y, w, h);
    Show(true);
}

void Tooltip::Paint(ID2D1DeviceContext* dc, float w, float h) {
    dc->FillRoundedRectangle(D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 6, 6), ui::Brush(dc, ui::kBg));
    dc->DrawRoundedRectangle(D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 6, 6), ui::Brush(dc, ui::kLine), 1);
    ui::Text(dc, text_.c_str(), RectF(10, 6, w - 10, h - 6), 13, ui::kText);
}

// ---------------------------------------------------------------- avisos

void Toast::Notify(const std::wstring& text, RECT anchor, float scale, UINT ms) {
    text_ = text;
    D2D1_SIZE_F ts = MeasureText(text, 380, 14);
    int w = Px(400 + 8, scale), h = Px(ts.height + 26, scale);
    if (!Exists() && !Create(0, 0, w, h)) return;
    POINT p = PlaceNear(anchor, w, h, Px(8, scale), false, hwnd_);
    SetBounds(p.x, p.y, w, h);
    Show(true);
    StartTimer(hwnd_, 1, ms);
}

void Toast::Paint(ID2D1DeviceContext* dc, float w, float h) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 8, 8);
    dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kBg));
    dc->DrawRoundedRectangle(rr, ui::Brush(dc, ui::kAccent), 1.5f);
    ui::Text(dc, text_.c_str(), RectF(14, 10, w - 14, h - 10), 14, ui::kText);
}

LRESULT Toast::Proc(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER || m == WM_LBUTTONUP) {
        StopTimer(hwnd_, 1);
        Show(false);
        return 0;
    }
    return Panel::Proc(m, w, l);
}

// ---------------------------------------------------------------- menú «Más»

namespace {
// Fila del menú: una opción, o varios botones en línea (con una etiqueta delante si hace falta).
struct MenuRow {
    Cmd cmd;
    bool sepBefore;
    S label = S::Count;  // S::Count: sin etiqueta
    Cmd segs[5] = {};
    int nsegs = 0;
};
const MenuRow kRows[] = {
    {Cmd::MenuPointer, true},
    {Cmd::MenuFocusRect, false},
    {Cmd::MenuTextMono, false},
    {Cmd::MenuTextBackground, false},
    {Cmd::MenuRounded, false},
    {Cmd::None, false, S::MenuShow, {Cmd::MenuClicks, Cmd::MenuHalo, Cmd::MenuKeys}, 3},
    {Cmd::None, true, S::Count, {Cmd::MenuZoom, Cmd::MenuFreeze, Cmd::MenuBoard}, 3},
    {Cmd::None, false, S::MenuBackground, {Cmd::MenuBoardDark, Cmd::MenuBoardLight, Cmd::MenuBoardTranslucent, Cmd::MenuBoardGrid}, 4},
    {Cmd::None, false, S::MenuClock, {Cmd::MenuClock1, Cmd::MenuClock3, Cmd::MenuClock5, Cmd::MenuClock10, Cmd::MenuClockCustom}, 5},
    {Cmd::None, false, S::Count, {Cmd::MenuNotes, Cmd::MenuViewer, Cmd::MenuMirror}, 3},
    {Cmd::None, false, S::Count, {Cmd::MenuSave, Cmd::MenuOpen, Cmd::MenuPng}, 3},
    {Cmd::MenuHide, true},
    {Cmd::MenuHideBar, false},
    {Cmd::MenuSettings, true},
    {Cmd::MenuQuit, false},
};
constexpr float kRowH = 32, kMenuW = 390, kPad = 6, kSep = 9, kFootH = 46, kLabelW = 92;
// Rejilla de herramientas arriba: una fila de iconos y debajo el nombre de la que está bajo el ratón.
constexpr float kCell = 34, kGridTop = 8, kGridLabel = 24;
constexpr float kGridH = kGridTop + kCell + kGridLabel;

D2D1_RECT_F CellRect(int i) {
    float left = (kMenuW - 9 * kCell) / 2;
    return RectF(left + i * kCell + 1, kGridTop, left + (i + 1) * kCell - 1, kGridTop + kCell);
}

float RowTop(int i) {
    float y = kGridH;
    for (int k = 0; k <= i; ++k) {
        if (kRows[k].sepBefore) y += kSep;
        if (k < i) y += kRowH;
    }
    return y;
}

float MenuHeight() { return RowTop((int)std::size(kRows) - 1) + kRowH + kSep + kFootH; }

// La fila de la cuenta atrás cambia a un solo botón «Parar» mientras corre.
int Segments(const MenuRow& r, const Cmd** segs) {
    static const Cmd stop[1] = {Cmd::MenuClockStop};
    if (r.nsegs == 5 && r.segs[0] == Cmd::MenuClock1 && g_app.CountdownOn()) {
        *segs = stop;
        return 1;
    }
    *segs = r.segs;
    return r.nsegs;
}

D2D1_RECT_F SegRect(const MenuRow& r, int i, int n, float top) {
    float left = kPad + 4 + (r.label != S::Count ? kLabelW : 0), right = kMenuW - kPad - 4, gap = 4;
    float w = (right - left - gap * (n - 1)) / n;
    return RectF(left + i * (w + gap), top + 3, left + i * (w + gap) + w, top + kRowH - 3);
}

std::wstring SegLabel(Cmd c) {
    switch (c) {
    case Cmd::MenuZoom: return Tx(S::MenuZoom);
    case Cmd::MenuFreeze: return Tx(S::MenuFreeze);
    case Cmd::MenuBoard: return Tx(S::MenuBoard);
    case Cmd::MenuBoardDark: return Tx(S::MenuBoardDark);
    case Cmd::MenuBoardLight: return Tx(S::MenuBoardLight);
    case Cmd::MenuBoardTranslucent: return Tx(S::MenuBoardTranslucent);
    case Cmd::MenuBoardGrid: return Tx(S::MenuBoardGrid);
    case Cmd::MenuClock1: return L"1";
    case Cmd::MenuClock3: return L"3";
    case Cmd::MenuClock5: return L"5";
    case Cmd::MenuClock10: return L"10";
    case Cmd::MenuClockCustom: return std::to_wstring(g_app.CountdownMinutes());
    case Cmd::MenuClockStop: return Tx(S::MenuClockStop);
    case Cmd::MenuNotes: return Tx(S::MenuNotes);
    case Cmd::MenuViewer: return Tx(S::MenuViewer);
    case Cmd::MenuMirror: return Tx(S::MenuMirror);
    case Cmd::MenuClicks: return Tx(S::MenuClicks);
    case Cmd::MenuHalo: return Tx(S::MenuHalo);
    case Cmd::MenuKeys: return Tx(S::MenuKeys);
    case Cmd::MenuSave: return Tx(S::MenuSave);
    case Cmd::MenuOpen: return Tx(S::MenuOpen);
    case Cmd::MenuPng: return Tx(S::MenuPng);
    default: return L"";
    }
}

bool SegActive(Cmd c) {
    switch (c) {
    case Cmd::MenuZoom: return g_app.Zooming() || g_app.LiveZooming();
    case Cmd::MenuFreeze: return g_app.FrozenStill();
    case Cmd::MenuBoard: return g_app.OnBoard();
    case Cmd::MenuBoardDark: return g_app.GetBoardStyle() == BoardStyle::Dark;
    case Cmd::MenuBoardLight: return g_app.GetBoardStyle() == BoardStyle::Light;
    case Cmd::MenuBoardTranslucent: return g_app.GetBoardStyle() == BoardStyle::Translucent;
    case Cmd::MenuBoardGrid: return g_app.BoardGrid();
    case Cmd::MenuNotes: return g_app.NotesVisible();
    case Cmd::MenuViewer: return g_app.ViewerVisible();
    case Cmd::MenuMirror: return g_app.MirrorVisible() || g_app.MirrorPicking();
    case Cmd::MenuClicks: return g_app.ClickRings();
    case Cmd::MenuHalo: return g_app.Halo();
    case Cmd::MenuKeys: return g_app.ShowKeys();
    default: return false;
    }
}

std::wstring Hint(Cmd c) {
    switch (c) {
    case Cmd::MenuZoom: return Fmt(S::HintLiveZoom, g_app.HotkeyText(HotkeyId::Zoom));
    case Cmd::MenuFreeze: return Tx(S::HintFreeze);
    case Cmd::MenuBoard: return Fmt(S::HintBoard, g_app.HotkeyText(HotkeyId::Board));
    case Cmd::MenuBoardDark:
    case Cmd::MenuBoardLight:
    case Cmd::MenuBoardTranslucent: return Tx(S::HintBoardStyle);
    case Cmd::MenuBoardGrid: return Tx(S::HintGrid);
    case Cmd::MenuClock1:
    case Cmd::MenuClock3:
    case Cmd::MenuClock5:
    case Cmd::MenuClock10:
    case Cmd::MenuClockCustom: return Tx(S::HintClock);
    case Cmd::MenuClockStop: return Tx(S::HintClockStop);
    case Cmd::MenuNotes: return Fmt(S::HintNotes, g_app.HotkeyText(HotkeyId::Notes));
    case Cmd::MenuViewer: return Tx(S::HintViewer);
    case Cmd::MenuMirror: return Tx(S::HintMirror);
    case Cmd::MenuClicks: return Tx(S::HintClicks);
    case Cmd::MenuHalo: return Tx(S::HintHalo);
    case Cmd::MenuKeys: return Tx(S::HintKeys);
    case Cmd::MenuSave: return Tx(S::HintSave);
    case Cmd::MenuOpen: return Tx(S::HintOpen);
    case Cmd::MenuPng: return Tx(S::HintPng);
    default: return L"";
    }
}
}  // namespace

void Menu::Open(RECT anchor, float scale) {
    int w = Px(kMenuW, scale), h = Px(MenuHeight(), scale);
    if (!Exists() && !Create(0, 0, w, h)) return;
    POINT p = PlaceNear(anchor, w, h, Px(4, scale), true, hwnd_);
    hover_ = Cmd::None;
    tracking_ = false;
    SetBounds(p.x, p.y, w, h);
    Show(true);
}

Cmd Menu::HitTest(LPARAM l) const {
    float x = GET_X_LPARAM_SAFE(l) / Scale(), y = GET_Y_LPARAM_SAFE(l) / Scale();
    for (int i = 0; i < 9; ++i) {
        D2D1_RECT_F r = CellRect(i);
        if (x >= r.left - 1 && x < r.right + 1 && y >= r.top && y < r.bottom) return (Cmd)((int)Cmd::ToolExtra0 + i);
    }
    for (int i = 0; i < (int)std::size(kRows); ++i) {
        float top = RowTop(i);
        if (y < top || y >= top + kRowH) continue;
        if (!kRows[i].nsegs) return kRows[i].cmd;
        const Cmd* segs;
        int n = Segments(kRows[i], &segs);
        for (int k = 0; k < n; ++k) {
            D2D1_RECT_F r = SegRect(kRows[i], k, n, top);
            if (x >= r.left - 2 && x < r.right + 2) return segs[k];
        }
        return Cmd::None;
    }
    return Cmd::None;
}

POINT Menu::ItemCenter(Cmd c) const {
    RECT wr{};
    GetWindowRect(hwnd_, &wr);
    float s = Scale();
    for (int i = 0; i < (int)std::size(kRows); ++i) {
        float top = RowTop(i);
        if (kRows[i].cmd == c && !kRows[i].nsegs)
            return {wr.left + (LONG)(kMenuW / 2 * s), wr.top + (LONG)((top + kRowH / 2) * s)};
        const Cmd* segs;
        int n = Segments(kRows[i], &segs);
        for (int k = 0; k < n; ++k)
            if (segs[k] == c) {
                D2D1_RECT_F r = SegRect(kRows[i], k, n, top);
                return {wr.left + (LONG)((r.left + r.right) / 2 * s), wr.top + (LONG)((r.top + r.bottom) / 2 * s)};
            }
    }
    return {wr.left, wr.top};
}

void Menu::Paint(ID2D1DeviceContext* dc, float w, float h) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 8, 8);
    dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kBg));
    dc->DrawRoundedRectangle(rr, ui::Brush(dc, ui::kLine), 1);
    int named = -1;
    for (int i = 0; i < 9; ++i) {
        D2D1_RECT_F r = CellRect(i);
        Cmd c = (Cmd)((int)Cmd::ToolExtra0 + i);
        bool active = kExtraTools[i] == core::Tool::Focus ? g_app.FocusOn() : g_app.Tool() == kExtraTools[i];
        if (active) dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6, 6), ui::Brush(dc, ui::kAccent));
        else if (hover_ == c) dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6, 6), ui::Brush(dc, ui::kBgHover));
        DrawToolIcon(dc, kExtraTools[i], r, ui::kText);
        if (hover_ == c || (named < 0 && active && kExtraTools[i] != core::Tool::Focus)) named = i;
    }
    if (named >= 0) {
        static const S names[9] = {S::ToolNumber, S::ToolFocus, S::ToolEllipse, S::ToolLine, S::ToolText,
                                   S::ToolEraser, S::ToolSelect, S::ToolLaser, S::ToolCensor};
        std::wstring label = named == 1 ? Fmt(S::ToolFocus, g_app.HotkeyText(HotkeyId::Focus)) : Tx(names[named]);
        ui::Text(dc, label.c_str(), RectF(kPad, kGridTop + kCell + 3, w - kPad, kGridH), 12.5f, ui::kMuted, false, true);
    }
    for (int i = 0; i < (int)std::size(kRows); ++i) {
        float top = RowTop(i);
        const MenuRow& row = kRows[i];
        if (row.sepBefore) dc->DrawLine({10, top - kSep / 2}, {w - 10, top - kSep / 2}, ui::Brush(dc, ui::kLine), 1);
        if (row.nsegs) {
            if (row.label != S::Count)
                ui::Text(dc, Tx(row.label), RectF(kPad + 10, top, kPad + kLabelW, top + kRowH), 13.f, ui::kMuted);
            const Cmd* segs;
            int n = Segments(row, &segs);
            for (int k = 0; k < n; ++k) {
                D2D1_RECT_F r = SegRect(row, k, n, top);
                bool active = SegActive(segs[k]);
                uint32_t fill = active ? ui::kAccent : hover_ == segs[k] ? ui::kBgHover : 0x18FFFFFF;
                dc->FillRoundedRectangle(D2D1::RoundedRect(r, 5, 5), ui::Brush(dc, fill));
                ui::Text(dc, SegLabel(segs[k]).c_str(), r, 12.5f, ui::kText, false, true);
            }
            continue;
        }
        D2D1_RECT_F r = RectF(kPad, top, w - kPad, top + kRowH);
        if (hover_ == row.cmd) dc->FillRoundedRectangle(D2D1::RoundedRect(r, 5, 5), ui::Brush(dc, ui::kBgHover));
        Cmd rc = row.cmd;
        bool checked = (rc == Cmd::MenuRounded && g_app.Rounded()) || (rc == Cmd::MenuHide && g_app.Hidden()) ||
                       (rc == Cmd::MenuFocusRect && g_app.FocusRect()) || (rc == Cmd::MenuPointer && g_app.PointerOn()) || (rc == Cmd::MenuTextMono && g_app.TextMono()) ||
                       (rc == Cmd::MenuTextBackground && g_app.TextBackground());
        if (checked) Poly(dc, {{r.left + 10, top + 16}, {r.left + 14, top + 20}, {r.left + 22, top + 11}}, ui::kText, 2);
        std::wstring label;
        switch (rc) {
        case Cmd::MenuFocusRect: label = Tx(S::MenuFocusRect); break;
        case Cmd::MenuPointer: label = Fmt(S::MenuPointer, g_app.HotkeyText(HotkeyId::Laser)); break;
        case Cmd::MenuTextMono: label = Tx(S::MenuTextMono); break;
        case Cmd::MenuTextBackground: label = Tx(S::MenuTextBackground); break;
        case Cmd::MenuRounded: label = Tx(S::MenuRounded); break;
        case Cmd::MenuHide: label = Fmt(S::MenuHide, g_app.HotkeyText(HotkeyId::Hide)); break;
        case Cmd::MenuHideBar: label = Tx(S::MenuHideBar); break;
        case Cmd::MenuSettings: label = Tx(S::MenuSettings); break;
        default: label = Tx(S::MenuQuit); break;
        }
        ui::Text(dc, label.c_str(), RectF(r.left + 32, top, r.right - 8, top + kRowH), 13.5f, ui::kText);
    }
    // Pie: qué hace lo que está bajo el ratón, con su atajo.
    float foot = h - kFootH;
    dc->DrawLine({10, foot - kSep / 2 + 4}, {w - 10, foot - kSep / 2 + 4}, ui::Brush(dc, ui::kLine), 1);
    std::wstring hint = Hint(hover_);
    if (!hint.empty()) ui::Text(dc, hint.c_str(), RectF(kPad + 6, foot, w - kPad - 6, h - 4), 11.5f, ui::kMuted);
}

LRESULT Menu::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEMOVE: {
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&t);
        }
        Cmd c = HitTest(l);
        if (c != hover_) {
            hover_ = c;
            Invalidate();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        Close();
        return 0;
    case WM_LBUTTONUP: {
        Cmd c = HitTest(l);
        if (c == Cmd::None) return 0;
        if (IsExtra(c)) {
            Close();
            g_app.SetTool(kExtraTools[(int)c - (int)Cmd::ToolExtra0], true);
            return 0;
        }
        // Las opciones se quedan abiertas para poder marcar varias; las acciones lo cierran.
        switch (c) {
        case Cmd::MenuFocusRect: g_app.SetFocusRect(!g_app.FocusRect()); Invalidate(); return 0;
        case Cmd::MenuPointer: g_app.SetPointer(!g_app.PointerOn()); Invalidate(); return 0;
        case Cmd::MenuTextMono: g_app.SetTextMono(!g_app.TextMono()); Invalidate(); return 0;
        case Cmd::MenuTextBackground: g_app.SetTextBackground(!g_app.TextBackground()); Invalidate(); return 0;
        case Cmd::MenuRounded: g_app.SetRounded(!g_app.Rounded()); Invalidate(); return 0;
        case Cmd::MenuBoardDark: g_app.SetBoardStyle(BoardStyle::Dark); Invalidate(); return 0;
        case Cmd::MenuBoardLight: g_app.SetBoardStyle(BoardStyle::Light); Invalidate(); return 0;
        case Cmd::MenuBoardTranslucent: g_app.SetBoardStyle(BoardStyle::Translucent); Invalidate(); return 0;
        case Cmd::MenuBoardGrid: g_app.SetBoardGrid(!g_app.BoardGrid()); Invalidate(); return 0;
        default: break;
        }
        Close();
        switch (c) {
        case Cmd::MenuHide: g_app.SetHidden(!g_app.Hidden()); break;
        case Cmd::MenuHideBar: g_app.ShowBar(false); break;
        case Cmd::MenuSettings: g_app.OpenSettings(); break;
        case Cmd::MenuQuit: g_app.Quit(); break;
        case Cmd::MenuZoom: g_app.ToggleZoom(); break;
        case Cmd::MenuFreeze: g_app.ToggleFreeze(); break;
        case Cmd::MenuBoard: g_app.ToggleBoard(); break;
        case Cmd::MenuClock1: g_app.StartCountdown(60); break;
        case Cmd::MenuClock3: g_app.StartCountdown(180); break;
        case Cmd::MenuClock5: g_app.StartCountdown(300); break;
        case Cmd::MenuClock10: g_app.StartCountdown(600); break;
        case Cmd::MenuClockCustom: g_app.StartCountdown(g_app.CountdownMinutes() * 60); break;
        case Cmd::MenuClockStop: g_app.StopCountdown(); break;
        case Cmd::MenuNotes: g_app.ToggleNotes(); break;
        case Cmd::MenuViewer: g_app.ToggleViewer(); break;
        case Cmd::MenuMirror: g_app.ToggleMirror(); break;
        case Cmd::MenuClicks: g_app.SetClickRings(!g_app.ClickRings()); break;
        case Cmd::MenuHalo: g_app.SetHalo(!g_app.Halo()); break;
        case Cmd::MenuKeys: g_app.SetShowKeys(!g_app.ShowKeys()); break;
        case Cmd::MenuSave: g_app.SaveSession(); break;
        case Cmd::MenuOpen: g_app.OpenSession(); break;
        case Cmd::MenuPng: g_app.SavePng(); break;
        default: break;
        }
        return 0;
    }
    }
    return Panel::Proc(m, w, l);
}

// ---------------------------------------------------------------- barra

void Bar::Layout() {
    items_.clear();
    if (g_app.BarCollapsed()) {
        widthDip_ = heightDip_ = 44;
        items_.push_back({Cmd::Expand, RectF(4, 4, 40, 40)});
        return;
    }
    float x = 5;
    const float y = 6, h = 32;
    auto add = [&](Cmd c, float w) {
        items_.push_back({c, RectF(x, y, x + w, y + h)});
        x += w + 2;
    };
    auto sep = [&] {
        items_.push_back({Cmd::None, RectF(x + 2, y + 6, x + 3, y + h - 6)});  // separador
        x += 7;
    };
    add(Cmd::Grip, 14);
    add(Cmd::Mode, 32);
    sep();
    for (Cmd c : {Cmd::Pen, Cmd::Highlighter, Cmd::Arrow, Cmd::Rect}) add(c, 32);
    sep();
    for (int i = 0; i < 6; ++i) add((Cmd)((int)Cmd::Color0 + i), 24);
    sep();
    add(Cmd::Thinner, 22);
    add(Cmd::WidthPreview, 28);
    add(Cmd::Thicker, 22);
    sep();
    for (Cmd c : {Cmd::Temporal, Cmd::Undo, Cmd::Redo, Cmd::Clear, Cmd::Copy}) add(c, 32);
    sep();
    add(Cmd::More, 32);
    add(Cmd::Collapse, 24);
    widthDip_ = x + 3;
    heightDip_ = 44;
}

SIZE Bar::SizePx() const { return {Px(widthDip_, Scale()), Px(heightDip_, Scale())}; }

bool Bar::Init() {
    POINT c;
    GetCursorPos(&c);
    HMONITOR mon = MonitorFromPoint(c, MONITOR_DEFAULTTOPRIMARY);
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
    dpi_ = dx;
    Layout();
    SIZE s = SizePx();
    if (!Create(0, 0, s.cx, s.cy)) return false;
    PlaceOnMonitor(mon);
    return true;
}

void Bar::PlaceOnMonitor(HMONITOR mon) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
    dpi_ = dx;
    Layout();
    SIZE s = SizePx();
    POINT p;
    int x, y;
    if (g_app.BarPosFor(mi.szDevice, &p)) {
        x = mi.rcMonitor.left + p.x;
        y = mi.rcMonitor.top + p.y;
    } else {
        x = (mi.rcWork.left + mi.rcWork.right - s.cx) / 2;
        y = mi.rcWork.top + Px(12, Scale());
    }
    SetBounds(x, y, s.cx, s.cy);
    ClampToMonitor();
}

void Bar::ClampToMonitor() {
    RECT r = Bounds(), work = WorkAreaOf(hwnd_);
    int w = r.right - r.left, h = r.bottom - r.top;
    int x = std::clamp((int)r.left, (int)work.left, std::max((int)work.left, (int)work.right - w));
    int y = std::clamp((int)r.top, (int)work.top, std::max((int)work.top, (int)work.bottom - h));
    if (x != r.left || y != r.top) SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

void Bar::SetCollapsed(bool) {
    CloseTransient();
    RECT r = Bounds();
    Layout();
    SIZE s = SizePx();
    SetBounds(r.left, r.top, s.cx, s.cy);
    ClampToMonitor();
}

void Bar::OnDpiChanged(const RECT& suggested) {
    Layout();
    SIZE s = SizePx();
    SetBounds(suggested.left, suggested.top, s.cx, s.cy);
}

void Bar::CloseTransient() {
    StopTimer(hwnd_, 1);
    tip.Hide();
    menu.Close();
}

void Bar::Notify(const std::wstring& text, UINT ms) {
    if (!Exists()) return;
    toast.Notify(text, Bounds(), Scale(), ms);
}

void Bar::AskCensors(int n) {
    if (!Exists()) return;
    toast.Show(false);
    confirm.Ask(n, Bounds(), Scale());
}

bool Bar::RecreateAll() {
    g_roundStyle.reset();
    return RecreateGraphics() && tip.RecreateGraphics() && toast.RecreateGraphics() && menu.RecreateGraphics() &&
           confirm.RecreateGraphics();
}

void Bar::DestroyAll() {
    tip.Destroy();
    toast.Destroy();
    menu.Destroy();
    confirm.Destroy();
    Destroy();
    g_roundStyle.reset();
}

void Bar::RaiseAll() {
    Raise();
    if (menu.Visible()) menu.Raise();
    if (toast.Visible()) toast.Raise();
    if (confirm.Visible()) confirm.Raise();
}

Cmd Bar::HitTest(LPARAM l) const {
    float x = GET_X_LPARAM_SAFE(l) / Scale(), y = GET_Y_LPARAM_SAFE(l) / Scale();
    for (const Item& it : items_)
        if (it.cmd != Cmd::None && x >= it.r.left && x < it.r.right && y >= it.r.top - 6 && y < it.r.bottom + 6) return it.cmd;
    return Cmd::None;
}

D2D1_RECT_F Bar::ItemRect(Cmd c) const {
    for (const Item& it : items_)
        if (it.cmd == c) return it.r;
    return {};
}

std::wstring Bar::TooltipFor(Cmd c) const {
    switch (c) {
    case Cmd::Grip: return Tx(S::Grip);
    case Cmd::Mode: return Fmt(g_app.Drawing() ? S::ModeMouse : S::ModeDraw, g_app.HotkeyText(HotkeyId::Draw));
    case Cmd::Pen: return Tx(S::ToolPen);
    case Cmd::Highlighter: return Tx(S::ToolHighlighter);
    case Cmd::Arrow: return Tx(S::ToolArrow);
    case Cmd::Rect: return Tx(S::ToolRect);
    case Cmd::Thinner: return Tx(S::WidthDown);
    case Cmd::Thicker: return Tx(S::WidthUp);
    case Cmd::WidthPreview: return Tx(S::Width);
    case Cmd::Temporal: return Tx(S::Temporal);
    case Cmd::Undo: return Tx(S::Undo);
    case Cmd::Redo: return Tx(S::Redo);
    case Cmd::Clear: return Fmt(S::Clear, g_app.HotkeyText(HotkeyId::Clear));
    case Cmd::Copy: return Tx(S::Copy);
    case Cmd::More: {
        for (int i = 0; i < 9; ++i)
            if (kExtraTools[i] == g_app.Tool()) {
                static const S names[9] = {S::ToolNumber, S::ToolFocus, S::ToolEllipse, S::ToolLine, S::ToolText,
                                           S::ToolEraser, S::ToolSelect, S::ToolLaser, S::ToolCensor};
                return std::wstring(Tx(names[i])) + L" · " + Tx(S::MoreTools);
            }
        return Tx(S::More);
    }
    case Cmd::Collapse: return Tx(S::Collapse);
    case Cmd::Expand: return Tx(S::Expand);
    default: return IsColor(c) ? Tx(S::Color) : L"";
    }
}

void Bar::Execute(Cmd c) {
    if (c != Cmd::More) menu.Close();
    switch (c) {
    case Cmd::Mode: g_app.ToggleDraw(); break;
    case Cmd::Pen: g_app.SetTool(core::Tool::Pen, true); break;
    case Cmd::Highlighter: g_app.SetTool(core::Tool::Highlighter, true); break;
    case Cmd::Arrow: g_app.SetTool(core::Tool::Arrow, true); break;
    case Cmd::Rect: g_app.SetTool(core::Tool::Rect, true); break;
    case Cmd::Thinner: g_app.SetWidth(g_app.WidthRef() - 1); break;
    case Cmd::Thicker: g_app.SetWidth(g_app.WidthRef() + 1); break;
    case Cmd::Temporal: g_app.SetTemporal(!g_app.Temporal()); break;
    case Cmd::Undo: g_app.Undo(); break;
    case Cmd::Redo: g_app.Redo(); break;
    case Cmd::Clear: g_app.ClearAll(); break;
    case Cmd::Copy: g_app.CopyScreen(false); break;
    case Cmd::More: {
        if (menu.Visible()) {
            menu.Close();
        } else {
            D2D1_RECT_F r = ItemRect(Cmd::More);
            RECT b = Bounds();
            float s = Scale();
            RECT a = {b.left + (LONG)(r.left * s), b.top, b.left + (LONG)(r.right * s), b.bottom};
            menu.Open(a, s);
        }
        break;
    }
    case Cmd::Collapse: g_app.SetBarCollapsed(true); break;
    case Cmd::Expand: g_app.SetBarCollapsed(false); break;
    default:
        if (IsColor(c)) g_app.SetColor((int)c - (int)Cmd::Color0, true);
        break;
    }
}

void Bar::Paint(ID2D1DeviceContext* dc, float w, float h) {
    bool collapsed = g_app.BarCollapsed();
    if (collapsed) {
        D2D1_ELLIPSE e = D2D1::Ellipse({w / 2, h / 2}, w / 2 - 1, h / 2 - 1);
        dc->FillEllipse(e, ui::Brush(dc, g_app.Drawing() ? ui::kAccent : ui::kBg));
        dc->DrawEllipse(e, ui::Brush(dc, hover_ == Cmd::Expand ? ui::kText : ui::kLine), 1);
        Icon(dc, Cmd::Expand, RectF(0, 0, w, h), ui::kText);
        return;
    }
    D2D1_ROUNDED_RECT bg = D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 10, 10);
    dc->FillRoundedRectangle(bg, ui::Brush(dc, ui::kBg));
    dc->DrawRoundedRectangle(bg, ui::Brush(dc, ui::kLine), 1);
    for (const Item& it : items_) {
        if (it.cmd == Cmd::None) {
            dc->FillRectangle(it.r, ui::Brush(dc, ui::kLine));
            continue;
        }
        bool active = (it.cmd == Cmd::Mode && g_app.Drawing()) || (it.cmd == Cmd::Temporal && g_app.Temporal()) ||
                      (it.cmd == Cmd::Pen && g_app.Tool() == core::Tool::Pen) ||
                      (it.cmd == Cmd::Highlighter && g_app.Tool() == core::Tool::Highlighter) ||
                      (it.cmd == Cmd::Arrow && g_app.Tool() == core::Tool::Arrow) ||
                      (it.cmd == Cmd::Rect && g_app.Tool() == core::Tool::Rect);
        bool disabled = (it.cmd == Cmd::Undo && !g_app.CanUndo()) || (it.cmd == Cmd::Redo && !g_app.CanRedo());
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(it.r, 6, 6);
        if (active) dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kAccent));
        else if ((hover_ == it.cmd || pressed_ == it.cmd) && !disabled && it.cmd != Cmd::Grip && !IsColor(it.cmd))
            dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kBgHover));
        if (IsColor(it.cmd)) {
            int i = (int)it.cmd - (int)Cmd::Color0;
            float cx = (it.r.left + it.r.right) / 2, cy = (it.r.top + it.r.bottom) / 2;
            if (i == g_app.ColorIndex()) dc->DrawEllipse(D2D1::Ellipse({cx, cy}, 10.5f, 10.5f), ui::Brush(dc, ui::kText), 2);
            else if (hover_ == it.cmd) dc->DrawEllipse(D2D1::Ellipse({cx, cy}, 10.5f, 10.5f), ui::Brush(dc, ui::kMuted), 1.5f);
            Dot(dc, cx, cy, 7.5f, g_app.Palette()[i]);
            dc->DrawEllipse(D2D1::Ellipse({cx, cy}, 7.5f, 7.5f), ui::Brush(dc, 0x80FFFFFF), 1);
            continue;
        }
        if (it.cmd == Cmd::More) {
            bool extra = false;
            for (core::Tool t : kExtraTools) extra |= t == g_app.Tool();
            if (extra) {
                dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kAccent));
                DrawToolIcon(dc, g_app.Tool(), it.r, ui::kText);
                Dot(dc, it.r.right - 4, it.r.bottom - 4, 1.4f, ui::kText);  // hay más dentro
                continue;
            }
        }
        Icon(dc, it.cmd, it.r, disabled ? 0x80888888 : ui::kText);
    }
}

// ---------------------------------------------------------------- confirmación de las censuras

namespace {
constexpr float kAskW = 360, kAskH = 92;
}

void Confirm::Ask(int censors, RECT anchor, float scale) {
    censors_ = censors;
    hover_ = -1;
    tracking_ = false;
    int w = Px(kAskW, scale), h = Px(kAskH, scale);
    if (!Exists() && !Create(0, 0, w, h)) return;
    POINT p = PlaceNear(anchor, w, h, Px(8, scale), false, hwnd_);
    SetBounds(p.x, p.y, w, h);
    Show(true);
}

D2D1_RECT_F Confirm::ButtonRect(int i, float w, float h) const {
    float bw = 130, gap = 10, right = w - 14;
    float left = i == 1 ? right - bw : right - 2 * bw - gap;
    return RectF(left, h - 14 - 30, left + bw, h - 14);
}

int Confirm::HitTest(LPARAM l) const {
    float x = GET_X_LPARAM_SAFE(l) / Scale(), y = GET_Y_LPARAM_SAFE(l) / Scale();
    for (int i = 0; i < 2; ++i) {
        D2D1_RECT_F r = ButtonRect(i, w_ / Scale(), h_ / Scale());
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

POINT Confirm::ButtonCenter(int i) const {
    RECT b = Bounds();
    D2D1_RECT_F r = ButtonRect(i, w_ / Scale(), h_ / Scale());
    return {b.left + (LONG)((r.left + r.right) / 2 * Scale()), b.top + (LONG)((r.top + r.bottom) / 2 * Scale())};
}

void Confirm::Paint(ID2D1DeviceContext* dc, float w, float h) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 8, 8);
    dc->FillRoundedRectangle(rr, ui::Brush(dc, ui::kBg));
    dc->DrawRoundedRectangle(rr, ui::Brush(dc, ui::kAccent), 1.5f);
    wchar_t q[256];
    swprintf(q, 256, Tx(S::CensorAsk), censors_);
    ui::Text(dc, q, RectF(14, 12, w - 14, 40), 14, ui::kText);
    for (int i = 0; i < 2; ++i) {
        D2D1_RECT_F r = ButtonRect(i, w, h);
        uint32_t bg = i == 0 ? (hover_ == 0 ? 0xFF5D6BE0 : ui::kAccent) : (hover_ == 1 ? ui::kBgHover : 0xFF2C2E32);
        dc->FillRoundedRectangle(D2D1::RoundedRect(r, 6, 6), ui::Brush(dc, bg));
        ui::Text(dc, Tx(i == 0 ? S::CensorRemove : S::CensorKeep), r, 13.5f, ui::kText, i == 0, true);
    }
}

LRESULT Confirm::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEMOVE: {
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&t);
        }
        int hv = HitTest(l);
        if (hv != hover_) {
            hover_ = hv;
            Invalidate();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            Invalidate();
        }
        return 0;
    case WM_LBUTTONUP: {
        int hv = HitTest(l);
        if (hv < 0) return 0;
        Close();
        g_app.ConfirmClearCensors(hv == 0);
        return 0;
    }
    }
    return Panel::Proc(m, w, l);
}

LRESULT Bar::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEMOVE: {
        if (dragging_) {
            POINT c;
            GetCursorPos(&c);
            if (std::abs(c.x - dragStart_.x) + std::abs(c.y - dragStart_.y) > 4) moved_ = true;
            if (moved_)
                SetWindowPos(hwnd_, HWND_TOPMOST, winStart_.x + c.x - dragStart_.x, winStart_.y + c.y - dragStart_.y, 0, 0,
                             SWP_NOSIZE | SWP_NOACTIVATE);
            return 0;
        }
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&t);
        }
        Cmd c = HitTest(l);
        if (c != hover_) {
            hover_ = c;
            Invalidate();
            tip.Hide();
            StopTimer(hwnd_, 1);
            if (c != Cmd::None) StartTimer(hwnd_, 1, 600);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        hover_ = Cmd::None;
        StopTimer(hwnd_, 1);
        tip.Hide();
        Invalidate();
        return 0;
    case WM_TIMER:
        StopTimer(hwnd_, 1);
        if (hover_ != Cmd::None && !dragging_) {
            D2D1_RECT_F r = ItemRect(hover_);
            RECT b = Bounds();
            float s = Scale();
            RECT a = {b.left + (LONG)(r.left * s), b.top, b.left + (LONG)(r.right * s), b.bottom};
            tip.ShowAt(TooltipFor(hover_), a, s);
        }
        return 0;
    case WM_LBUTTONDOWN: {
        StopTimer(hwnd_, 1);
        tip.Hide();
        Cmd c = HitTest(l);
        pressed_ = c;
        if (c == Cmd::Grip || c == Cmd::Expand) {
            dragging_ = true;
            moved_ = false;
            GetCursorPos(&dragStart_);
            RECT b = Bounds();
            winStart_ = {b.left, b.top};
            SetCapture(hwnd_);
        }
        Invalidate();
        return 0;
    }
    case WM_LBUTTONUP: {
        Cmd c = HitTest(l);
        Cmd p = pressed_;
        pressed_ = Cmd::None;
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            if (moved_) {
                ClampToMonitor();
                g_app.SaveBarPos(hwnd_);
            } else if (p == Cmd::Expand) {
                Execute(Cmd::Expand);
            }
        } else if (c == p && c != Cmd::None) {
            Execute(c);
        }
        if (Exists()) Invalidate();
        return 0;
    }
    case WM_CAPTURECHANGED:
        dragging_ = false;
        return 0;
    case WM_MOUSEWHEEL:
        g_app.SetWidth(g_app.WidthRef() + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 1 : -1));
        return 0;
    }
    return Panel::Proc(m, w, l);
}
