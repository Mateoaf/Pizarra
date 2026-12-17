#include "app/panel.h"

#include <d2d1_1helper.h>

#include <algorithm>
#include <map>

#include "app/app.h"

static const wchar_t kClass[] = L"PizarraPanel";

bool Panel::Create(int x, int y, int w, int h, bool clickThrough) {
    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = StaticProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;
    w_ = w;
    h_ = h;
    DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP;
    if (clickThrough) ex |= WS_EX_TRANSPARENT | WS_EX_LAYERED;  // solo se mira: los clics lo atraviesan
    hwnd_ = CreateWindowExW(ex, kClass, L"", WS_POPUP, x, y, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        Log("CreateWindowEx(panel) falló: %lu", GetLastError());
        return false;
    }
    if (clickThrough) SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    dpi_ = GetDpiForWindow(hwnd_);
    // Lo que no debe ver el público. Si Windows no lo permite, se avisa.
    if (!g_showPanelsInCapture && !SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE)) {
        Log("SetWindowDisplayAffinity falló: %lu", GetLastError());
        g_app.ExcludeFailed();
    }
    HR(g_gfx.dcomp->CreateTargetForHwnd(hwnd_, TRUE, target_.put()));
    HR(g_gfx.dcomp->CreateVisual(visual_.put()));
    HR(target_->SetRoot(visual_.get()));
    return CreateSurface();
}

bool Panel::CreateSurface() {
    surf_.reset();
    HR(g_gfx.dcomp->CreateSurface(std::max(1, w_), std::max(1, h_), DXGI_FORMAT_B8G8R8A8_UNORM,
                                  DXGI_ALPHA_MODE_PREMULTIPLIED, surf_.put()));
    HR(visual_->SetContent(surf_.get()));
    return true;
}

bool Panel::RecreateGraphics() {
    if (!hwnd_) return true;
    surf_.reset();
    visual_.reset();
    target_.reset();
    HR(g_gfx.dcomp->CreateTargetForHwnd(hwnd_, TRUE, target_.put()));
    HR(g_gfx.dcomp->CreateVisual(visual_.put()));
    HR(target_->SetRoot(visual_.get()));
    if (!CreateSurface()) return false;
    Invalidate();
    return true;
}

void Panel::Destroy() {
    surf_.reset();
    visual_.reset();
    target_.reset();
    if (hwnd_) {
        ForgetTimers(hwnd_);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void Panel::SetBounds(int x, int y, int w, int h) {
    bool resized = w != w_ || h != h_;
    w_ = w;
    h_ = h;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    if (resized) CreateSurface();
    Invalidate();
}

RECT Panel::Bounds() const {
    RECT r{};
    if (hwnd_) GetWindowRect(hwnd_, &r);
    return r;
}

void Panel::Show(bool show) {
    if (!hwnd_) return;
    ShowWindow(hwnd_, show ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (show) Raise();
}

void Panel::Raise() {
    if (hwnd_) SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void Panel::Invalidate() {
    if (!surf_) return;
    ID2D1DeviceContext* dc = nullptr;
    POINT off{};
    if (!CheckDevice(surf_->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), (void**)&dc, &off), "Panel BeginDraw")) return;
    ++g_counters.panelDraws;
    float s = Scale();
    dc->SetDpi(96, 96);
    dc->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation((float)off.x, (float)off.y));
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    Paint(dc, w_ / s, h_ / s);
    dc->Release();
    CheckDevice(surf_->EndDraw(), "Panel EndDraw");
    g_gfx.Commit();
}

LRESULT Panel::Proc(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_CLOSE:  // barra, menús, avisos, ajustes: quien los cierra desde fuera cierra la app, en orden
        PostMessageW(g_app.MainWindow(), WM_CLOSE, 0, 0);
        return 0;
    case WM_DPICHANGED:
        dpi_ = HIWORD(w);
        OnDpiChanged(*(RECT*)l);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(hwnd_, m, w, l);
}

LRESULT CALLBACK Panel::StaticProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* p = (Panel*)((CREATESTRUCTW*)l)->lpCreateParams;
        p->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)p);
    }
    auto* self = (Panel*)GetWindowLongPtrW(h, GWLP_USERDATA);
    return self ? self->Proc(m, w, l) : DefWindowProcW(h, m, w, l);
}

namespace ui {

static Com<ID2D1SolidColorBrush> g_brush;
static std::map<int, Com<IDWriteTextFormat>> g_fonts;

D2D1_COLOR_F Color(uint32_t c) {
    return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, ((c >> 24) & 255) / 255.f);
}

ID2D1SolidColorBrush* Brush(ID2D1DeviceContext* dc, uint32_t argb) {
    if (!g_brush) dc->CreateSolidColorBrush(Color(argb), g_brush.put());
    else g_brush->SetColor(Color(argb));
    return g_brush.get();
}

IDWriteTextFormat* Font(float size, bool bold) {
    int key = (int)(size * 10) * 2 + bold;
    auto& f = g_fonts[key];
    if (!f) {
        g_gfx.dw->CreateTextFormat(L"Segoe UI", nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", f.put());
        if (f) f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }
    return f.get();
}

void Text(ID2D1DeviceContext* dc, const wchar_t* s, D2D1_RECT_F r, float size, uint32_t argb, bool bold, bool center) {
    IDWriteTextFormat* f = Font(size, bold);
    if (!f) return;
    f->SetTextAlignment(center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    dc->DrawText(s, (UINT32)wcslen(s), f, r, Brush(dc, argb));
}

float TextHeight(const wchar_t* s, float width, float size) {
    Com<IDWriteTextLayout> lay;
    IDWriteTextFormat* f = Font(size);
    if (!f || FAILED(g_gfx.dw->CreateTextLayout(s, (UINT32)wcslen(s), f, width, 10000, lay.put()))) return size * 1.4f;
    DWRITE_TEXT_METRICS m;
    lay->GetMetrics(&m);
    return m.height;
}

void ReleaseResources() {
    g_brush.reset();
    g_fonts.clear();
}

}  // namespace ui
