#include "app/settingswin.h"

#include <d2d1_1helper.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/text.h"
#include "core/settings.h"

using D2D1::RectF;
using Kind = SettingsWindow::Kind;

namespace {
// Medidas en DIP. Dos columnas: a la izquierda lo general y los atajos; a la derecha el dibujo y las opciones.
constexpr float kW = 780, kTitleH = 50, kRowH = 32, kHeadH = 34, kPad = 22, kColGap = 30, kFootH = 56;
constexpr float kColW = (kW - 2 * kPad - kColGap) / 2;
constexpr float kLeft = kPad, kRight = kPad + kColW + kColGap;
constexpr float kLabelW = 176;  // ancho de las etiquetas de la izquierda de cada fila
constexpr uint32_t kBad = 0xFFFF6B6B, kGood = 0xFF7EE787, kField = 0xFF2C2E33;

const S kOptions[] = {S::SetOptClicks, S::SetOptHalo, S::SetOptKeys, S::SetOptFocusRect, S::SetOptMono, S::SetOptTextBg,
                      S::SetOptRounded};
constexpr int kOptionCount = (int)(sizeof kOptions / sizeof kOptions[0]);

bool OptionOn(int i) {
    switch (i) {
    case 0: return g_app.ClickRings();
    case 1: return g_app.Halo();
    case 2: return g_app.ShowKeys();
    case 3: return g_app.FocusRect();
    case 4: return g_app.TextMono();
    case 5: return g_app.TextBackground();
    default: return g_app.Rounded();
    }
}

void ToggleOption(int i) {
    switch (i) {
    case 0: g_app.SetClickRings(!g_app.ClickRings()); break;
    case 1: g_app.SetHalo(!g_app.Halo()); break;
    case 2: g_app.SetShowKeys(!g_app.ShowKeys()); break;
    case 3: g_app.SetFocusRect(!g_app.FocusRect()); break;
    case 4: g_app.SetTextMono(!g_app.TextMono()); break;
    case 5: g_app.SetTextBackground(!g_app.TextBackground()); break;
    default: g_app.SetRounded(!g_app.Rounded()); break;
    }
}

std::wstring Number(double v, int decimals, const wchar_t* unit) {
    wchar_t b[32];
    swprintf(b, 32, decimals ? L"%.1f %ls" : L"%.0f %ls", v, unit);
    if (g_app.Spanish())  // coma decimal
        for (wchar_t* p = b; *p; ++p)
            if (*p == L'.') *p = L',';
    return b;
}

void Box(ID2D1DeviceContext* dc, D2D1_RECT_F r, uint32_t fill, uint32_t line = 0, float radius = 6) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
    dc->FillRoundedRectangle(rr, ui::Brush(dc, fill));
    if (line) dc->DrawRoundedRectangle(rr, ui::Brush(dc, line), 1.2f);
}
}  // namespace

bool SettingsWindow::Open() {
    float height = 0;
    Layout(&height);
    // En el centro del área de trabajo del monitor del cursor, a la escala de ese monitor.
    POINT c;
    GetCursorPos(&c);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST), &mi);
    if (!Exists() && !Create(mi.rcWork.left, mi.rcWork.top, 100, 100)) return false;
    float s = Scale();
    int w = (int)std::ceil(kW * s), h = (int)std::ceil(height * s);
    int x = (mi.rcWork.left + mi.rcWork.right - w) / 2, y = std::max(mi.rcWork.top, (mi.rcWork.top + mi.rcWork.bottom - h) / 2);
    SetBounds(x, y, w, h);
    Show(true);
    return true;
}

std::vector<SettingsWindow::Item> SettingsWindow::Layout(float* height) const {
    std::vector<Item> v;
    auto add = [&](Kind k, int i, D2D1_RECT_F r) { v.push_back({k, i, r}); };
    add(Kind::Close, 0, RectF(kW - 46, 10, kW - 12, 40));
    // Izquierda.
    float y = kTitleH + kHeadH;
    float segL = kLeft + kLabelW, segW = (kColW - kLabelW - 6) / 2;
    add(Kind::Lang, 0, RectF(segL, y + 3, segL + segW, y + kRowH - 3));
    add(Kind::Lang, 1, RectF(segL + segW + 6, y + 3, kLeft + kColW, y + kRowH - 3));
    y += kRowH;
    add(Kind::Autostart, 0, RectF(kLeft, y + 3, kLeft + kColW, y + kRowH - 3));
    y += kRowH + kHeadH;
    for (int i = 1; i < (int)HotkeyId::Count; ++i, y += kRowH)
        add(Kind::Hotkey, i, RectF(kLeft + kLabelW, y + 3, kLeft + kColW, y + kRowH - 3));
    float leftBottom = y;
    // Derecha.
    y = kTitleH + kHeadH;
    float sw = 22, x0 = kRight + 97;
    for (int i = 0; i < 6; ++i) add(Kind::Swatch, i, RectF(x0 + i * 28, y + 5, x0 + i * 28 + sw, y + 5 + sw));
    add(Kind::ResetColors, 0, RectF(kRight + kColW - 86, y + 4, kRight + kColW, y + kRowH - 4));
    y += kRowH;
    for (int i = 0; i < 18; ++i) {  // dos filas de nueve colores propuestos
        float px = kRight + 96 + (i % 9) * 26, py = y + 2 + (i / 9) * 24;
        add(Kind::Preset, i, RectF(px, py, px + 20, py + 20));
    }
    y += 52;
    const Kind pm[][2] = {{Kind::WidthMinus, Kind::WidthPlus},
                          {Kind::WaitMinus, Kind::WaitPlus},
                          {Kind::FadeMinus, Kind::FadePlus},
                          {Kind::ClockMinus, Kind::ClockPlus}};
    for (const auto& k : pm) {
        float r = kRight + kColW;
        add(k[0], 0, RectF(r - 140, y + 3, r - 110, y + kRowH - 3));
        add(k[1], 0, RectF(r - 30, y + 3, r, y + kRowH - 3));
        y += kRowH;
    }
    y += kHeadH;
    for (int i = 0; i < kOptionCount; ++i, y += kRowH) add(Kind::Option, i, RectF(kRight, y + 3, kRight + kColW, y + kRowH - 3));
    float bottom = std::max(leftBottom, y) + 14;
    add(Kind::OpenFile, 0, RectF(kLeft, bottom + 12, kLeft + 240, bottom + 42));
    add(Kind::Close, 1, RectF(kW - kPad - 110, bottom + 10, kW - kPad, bottom + 42));
    if (height) *height = bottom + kFootH;
    return v;
}

POINT SettingsWindow::ItemCenter(Kind k, int index) const {
    for (const Item& it : Layout(nullptr))
        if (it.kind == k && it.index == index)
            return {(LONG)std::lround((it.r.left + it.r.right) / 2 * Scale()), (LONG)std::lround((it.r.top + it.r.bottom) / 2 * Scale())};
    return {-1, -1};
}

SettingsWindow::Item SettingsWindow::HitTest(LPARAM l) const {
    float x = GET_X_LPARAM(l) / Scale(), y = GET_Y_LPARAM(l) / Scale();
    for (const Item& it : Layout(nullptr))
        if (x >= it.r.left && x < it.r.right && y >= it.r.top && y < it.r.bottom) return it;
    return {Kind::None, 0, {}};
}

void SettingsWindow::Paint(ID2D1DeviceContext* dc, float w, float h) {
    Box(dc, RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), 0xF81B1C1F, ui::kLine, 10);
    ui::Text(dc, Tx(S::SetTitle), RectF(kPad, 8, kW / 2, kTitleH - 6), 19, ui::kText, true);
    auto head = [&](S s, float x, float y) {
        ui::Text(dc, Tx(s), RectF(x, y + 6, x + kColW, y + kHeadH), 13, ui::kMuted, true);
        dc->DrawLine({x, y + kHeadH - 3}, {x + kColW, y + kHeadH - 3}, ui::Brush(dc, ui::kLine), 1);
    };
    auto label = [&](const std::wstring& s, float x, float y, uint32_t c = ui::kText) {
        ui::Text(dc, s.c_str(), RectF(x, y, x + kLabelW + 40, y + kRowH), 14, c);
    };
    auto hovered = [&](const Item& it) { return hover_.kind == it.kind && hover_.index == it.index; };
    float y = kTitleH;
    head(S::SetGeneral, kLeft, y);
    label(Tx(S::SetLanguage), kLeft, y + kHeadH);
    head(S::SetShortcuts, kLeft, y + kHeadH + 2 * kRowH);
    float hy = y + 2 * kHeadH + 2 * kRowH;
    for (int i = 1; i < (int)HotkeyId::Count; ++i, hy += kRowH) label(Tx((S)((int)S::SetKeyDraw + i - 1)), kLeft, hy);
    float ry = y;
    head(S::SetDrawing, kRight, ry);
    ui::Text(dc, Tx(S::SetColors), RectF(kRight, ry + kHeadH, kRight + 96, ry + kHeadH + kRowH), 14, ui::kText);
    ui::Text(dc, Tx(S::SetColorHint), RectF(kRight, ry + kHeadH + kRowH, kRight + 92, ry + kHeadH + kRowH + 52), 11, ui::kMuted);
    float vy = ry + kHeadH + kRowH + 52;
    const S pmLabels[] = {S::SetWidth, S::SetInkWait, S::SetInkFade, S::SetClock};
    const std::wstring values[] = {Number(g_app.WidthRef(), 0, L"px"), Number(g_app.InkWait(), 1, L"s"),
                                   Number(g_app.InkFadeTime(), 1, L"s"), Number(g_app.CountdownMinutes(), 0, L"min")};
    for (int i = 0; i < 4; ++i, vy += kRowH) {
        ui::Text(dc, Tx(pmLabels[i]), RectF(kRight, vy, kRight + kColW - 146, vy + kRowH), 14, ui::kText);
        float r = kRight + kColW;
        ui::Text(dc, values[i].c_str(), RectF(r - 110, vy, r - 30, vy + kRowH), 14, ui::kText, true, true);
    }
    head(S::SetOptions, kRight, vy);
    for (const Item& it : Layout(nullptr)) {
        D2D1_RECT_F r = it.r;
        bool hot = hovered(it);
        switch (it.kind) {
        case Kind::Close:
            if (it.index == 0) {
                if (hot) Box(dc, r, ui::kBgHover);
                float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                dc->DrawLine({cx - 6, cy - 6}, {cx + 6, cy + 6}, ui::Brush(dc, ui::kText), 1.6f);
                dc->DrawLine({cx + 6, cy - 6}, {cx - 6, cy + 6}, ui::Brush(dc, ui::kText), 1.6f);
            } else {
                Box(dc, r, hot ? 0xFF5A69E0 : ui::kAccent);
                ui::Text(dc, Tx(S::SetClose), r, 14, 0xFFFFFFFF, true, true);
            }
            break;
        case Kind::Lang: {
            bool on = g_app.Spanish() == (it.index == 0);
            Box(dc, r, on ? ui::kAccent : hot ? ui::kBgHover : kField);
            ui::Text(dc, it.index == 0 ? L"Español" : L"English", r, 14, ui::kText, on, true);
            break;
        }
        case Kind::Autostart:
        case Kind::Option: {
            bool on = it.kind == Kind::Autostart ? g_app.Autostart() : OptionOn(it.index);
            if (hot) Box(dc, r, ui::kBgHover);
            D2D1_RECT_F b = RectF(r.left + 4, r.top + 5, r.left + 20, r.top + 21);
            Box(dc, b, on ? ui::kAccent : kField, on ? 0 : ui::kMuted, 4);
            if (on) {
                ID2D1SolidColorBrush* br = ui::Brush(dc, 0xFFFFFFFF);
                dc->DrawLine({b.left + 3.5f, b.top + 8}, {b.left + 7, b.top + 11.5f}, br, 2);
                dc->DrawLine({b.left + 7, b.top + 11.5f}, {b.left + 13, b.top + 4.5f}, br, 2);
            }
            std::wstring t = it.kind == Kind::Autostart ? Tx(S::TrayAutostart) : Tx(kOptions[it.index]);
            ui::Text(dc, t.c_str(), RectF(r.left + 30, r.top, r.right, r.bottom), 14, ui::kText);
            break;
        }
        case Kind::Hotkey: {
            bool cap = capturing_ == it.index;
            bool busy = !g_app.HotkeyOk((HotkeyId)it.index);
            Box(dc, r, cap ? 0xFF33386B : hot ? ui::kBgHover : kField, cap ? ui::kAccent : busy ? kBad : 0);
            std::wstring t = cap ? Tx(S::SetPress) : g_app.HotkeyText((HotkeyId)it.index);
            if (busy && !cap) t += std::wstring(L"  · ") + Tx(S::SetBusy);
            ui::Text(dc, t.c_str(), r, 14, busy && !cap ? kBad : ui::kText, !cap, true);
            break;
        }
        case Kind::Swatch: {
            float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, rad = (r.right - r.left) / 2;
            if (editColor_ == it.index)
                dc->DrawEllipse(D2D1::Ellipse({cx, cy}, rad + 3.5f, rad + 3.5f), ui::Brush(dc, 0xFFFFFFFF), 2);
            dc->FillEllipse(D2D1::Ellipse({cx, cy}, rad, rad), ui::Brush(dc, g_app.Palette()[it.index]));
            dc->DrawEllipse(D2D1::Ellipse({cx, cy}, rad, rad), ui::Brush(dc, 0x66FFFFFF), 1);
            break;
        }
        case Kind::Preset: {
            Box(dc, r, kPresetColors[it.index], hot ? 0xFFFFFFFF : 0x55FFFFFF, 4);
            break;
        }
        case Kind::ResetColors:
            Box(dc, r, hot ? ui::kBgHover : kField);
            ui::Text(dc, Tx(S::SetReset), r, 12, ui::kText, false, true);
            break;
        case Kind::WidthMinus:
        case Kind::WaitMinus:
        case Kind::FadeMinus:
        case Kind::ClockMinus:
        case Kind::WidthPlus:
        case Kind::WaitPlus:
        case Kind::FadePlus:
        case Kind::ClockPlus: {
            bool minus = it.kind == Kind::WidthMinus || it.kind == Kind::WaitMinus || it.kind == Kind::FadeMinus ||
                         it.kind == Kind::ClockMinus;
            Box(dc, r, hot ? ui::kBgHover : kField);
            ui::Text(dc, minus ? L"−" : L"+", r, 16, ui::kText, true, true);
            break;
        }
        case Kind::OpenFile:
            ui::Text(dc, Tx(S::SetOpenFile), r, 13, hot ? ui::kText : ui::kMuted);
            break;
        default: break;
        }
    }
    // Resultado del último cambio de atajo.
    if (!message_.empty()) {
        float bottom = h - kFootH;
        ui::Text(dc, message_.c_str(), RectF(kLeft + 250, bottom + 4, kW - kPad - 124, bottom + kFootH - 4), 12,
                 messageBad_ ? kBad : kGood);
    }
}

void SettingsWindow::Click(const Item& it) {
    switch (it.kind) {
    case Kind::Close: PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 4, 0); return;
    case Kind::Lang: g_app.SetSpanish(it.index == 0); break;
    case Kind::Autostart: g_app.SetAutostart(!g_app.Autostart()); break;
    case Kind::Hotkey: StartCapture(it.index); break;
    case Kind::Swatch: editColor_ = it.index; break;
    case Kind::Preset: g_app.SetPaletteColor(editColor_, kPresetColors[it.index]); break;
    case Kind::ResetColors: g_app.ResetPalette(); break;
    case Kind::WidthMinus: g_app.SetWidth(g_app.WidthRef() - 1); break;
    case Kind::WidthPlus: g_app.SetWidth(g_app.WidthRef() + 1); break;
    case Kind::WaitMinus: g_app.SetInkTimes(g_app.InkWait() - 0.5, g_app.InkFadeTime()); break;
    case Kind::WaitPlus: g_app.SetInkTimes(g_app.InkWait() + 0.5, g_app.InkFadeTime()); break;
    case Kind::FadeMinus: g_app.SetInkTimes(g_app.InkWait(), g_app.InkFadeTime() - 0.1); break;
    case Kind::FadePlus: g_app.SetInkTimes(g_app.InkWait(), g_app.InkFadeTime() + 0.1); break;
    case Kind::ClockMinus: g_app.SetCountdownMinutes(g_app.CountdownMinutes() - 1); break;
    case Kind::ClockPlus: g_app.SetCountdownMinutes(g_app.CountdownMinutes() + 1); break;
    case Kind::Option: ToggleOption(it.index); break;
    case Kind::OpenFile: g_app.OpenSettingsFile(); break;
    default: break;
    }
    Invalidate();
}

void SettingsWindow::StartCapture(int id) {
    if (capturing_) EndCapture();
    capturing_ = id;
    message_.clear();
    g_app.SuspendHotkeys(true);  // si no, la combinación que ya es un atajo salta en vez de llegar aquí
    // Toma el teclado un momento (el clic ha sido en esta ventana, así que Windows lo permite).
    before_ = GetForegroundWindow();
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
}

void SettingsWindow::EndCapture() {
    if (!capturing_) return;
    capturing_ = 0;
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    g_app.SuspendHotkeys(false);
    if (GetForegroundWindow() == hwnd_ && before_ && IsWindow(before_)) SetForegroundWindow(before_);
    before_ = nullptr;
}

void SettingsWindow::CaptureKey(UINT vk, bool ctrl, bool alt, bool shift, bool win) {
    if (!capturing_) return;
    if (vk == VK_CONTROL || vk == VK_MENU || vk == VK_SHIFT || vk == VK_LWIN || vk == VK_RWIN || vk == VK_LCONTROL ||
        vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LSHIFT || vk == VK_RSHIFT)
        return;  // se espera a la tecla
    int id = capturing_;
    if (vk == VK_ESCAPE && !ctrl && !alt && !win) {  // cancelar
        EndCapture();
        Invalidate();
        return;
    }
    core::HotkeySpec h;
    h.ctrl = ctrl, h.alt = alt, h.shift = shift, h.win = win;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) h.key = std::string(1, (char)vk);
    else if (vk >= VK_F1 && vk <= VK_F24) h.key = "F" + std::to_string(vk - VK_F1 + 1);
    std::wstring other;
    HotkeyChange r = h.key.empty() ? HotkeyChange::Invalid : g_app.SetHotkey((HotkeyId)id, h, &other);
    EndCapture();
    std::wstring combo = FromUtf8(core::FormatHotkey(h));
    switch (r) {
    case HotkeyChange::Ok: message_ = Fmt(S::SetChanged, combo.c_str()); break;
    case HotkeyChange::Invalid: message_ = Tx(S::SetInvalid); break;
    case HotkeyChange::Types: message_ = Fmt(S::SetTypes, other.c_str()); break;
    case HotkeyChange::Duplicate: message_ = Fmt(S::SetDuplicate, other.c_str()); break;
    case HotkeyChange::Busy: message_ = combo + L": " + Tx(S::SetBusy); break;
    }
    messageBad_ = r != HotkeyChange::Ok;
    Invalidate();
}

LRESULT SettingsWindow::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE:
        return capturing_ ? MA_ACTIVATE : MA_NOACTIVATE;
    case WM_NCHITTEST: {  // se arrastra por el título
        POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(hwnd_, &p);
        float x = p.x / Scale(), y = p.y / Scale();
        if (y < kTitleH && x < kW - 50) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&t);
        }
        Item it = HitTest(l);
        if (it.kind != hover_.kind || it.index != hover_.index) {
            hover_ = it;
            Invalidate();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        hover_ = {Kind::None, 0, {}};
        Invalidate();
        return 0;
    case WM_LBUTTONUP: {
        Item it = HitTest(l);
        if (capturing_ && !(it.kind == Kind::Hotkey && it.index == capturing_)) {  // un clic fuera cancela
            EndCapture();
            Invalidate();
        }
        if (it.kind != Kind::None && !(it.kind == Kind::Hotkey && it.index == capturing_)) Click(it);
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (capturing_) {
            auto down = [](int vk) { return GetKeyState(vk) < 0; };
            CaptureKey((UINT)w, down(VK_CONTROL), down(VK_MENU), down(VK_SHIFT), down(VK_LWIN) || down(VK_RWIN));
            return 0;
        }
        if (w == VK_ESCAPE) {
            PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 4, 0);
            return 0;
        }
        break;
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_SYSKEYUP:
        if (capturing_) return 0;  // sin pitidos ni menú del sistema
        break;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_CLOSE) {  // Alt+F4 con los ajustes delante: se cierran solo ellos
            PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 4, 0);
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && capturing_) {  // se ha ido a otra ventana: se cancela
            capturing_ = 0;
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
            g_app.SuspendHotkeys(false);
            before_ = nullptr;
            Invalidate();
        }
        break;
    }
    return Panel::Proc(m, w, l);
}
