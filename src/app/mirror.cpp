#include "app/mirror.h"

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/canvas.h"
#include "app/text.h"

namespace {
const wchar_t kClass[] = L"PizarraEspejo";
const COLORREF kLetterbox = RGB(24, 24, 24);  // gris muy oscuro: se distingue del negro de lo que se refleja
Mirror* g_mirror = nullptr;                    // solo hay uno; los avisos de ventanas no llevan contexto

RECT FrameOf(HWND h) {
    RECT r{};
    // Sin los bordes invisibles de Windows 10 y 11: lo que se ve de la ventana.
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
    return r;
}
}  // namespace

Mirror::~Mirror() {
    Unhook();
    if (thumb_) DwmUnregisterThumbnail(thumb_);
    if (annot_) DwmUnregisterThumbnail(annot_);
    thumb_ = annot_ = nullptr;
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    if (g_mirror == this) g_mirror = nullptr;
    Log("Ventana espejo cerrada");
}

void Mirror::Unhook() {
    if (hookMove_) UnhookWinEvent(hookMove_);
    if (hookEnd_) UnhookWinEvent(hookEnd_);
    hookMove_ = hookEnd_ = nullptr;
}

bool Mirror::Open(HWND source) {
    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;
    if (!IsWindow(source)) return false;
    src_ = source;
    g_mirror = this;
    // Tamaño: la ventana a 1:1 si cabe. En otro monitor si lo hay (para no tapar la original); si no, en una
    // esquina a la mitad.
    RECT f = FrameOf(source);
    int fw = std::max(1L, f.right - f.left), fh = std::max(1L, f.bottom - f.top);
    HMONITOR srcMon = MonitorFromRect(&f, MONITOR_DEFAULTTONEAREST), place = srcMon;
    {
        HMONITOR pair[2] = {srcMon, srcMon};
        EnumDisplayMonitors(nullptr, nullptr,
                            [](HMONITOR h, HDC, LPRECT, LPARAM l) -> BOOL {
                                auto* p = (HMONITOR*)l;
                                if (h != p[0]) {
                                    p[1] = h;
                                    return FALSE;
                                }
                                return TRUE;
                            },
                            (LPARAM)pair);
        place = pair[1];
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(place, &mi);
    RECT work = mi.rcWork;
    float room = place == srcMon ? 0.5f : 0.9f;
    float fit = std::min({1.f, (work.right - work.left) * room / fw, (work.bottom - work.top) * room / fh});
    DWORD style = WS_OVERLAPPEDWINDOW, ex = 0;
    RECT r = {0, 0, (LONG)std::lround(fw * fit), (LONG)std::lround(fh * fit)};
    UINT dpi = 96;
    {
        HDC dc = GetDC(nullptr);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
    }
    AdjustWindowRectExForDpi(&r, style, FALSE, ex, dpi);
    int w = r.right - r.left, h = r.bottom - r.top, m = MulDiv(16, (int)dpi, 96);
    // Nombre fijo y reconocible en la lista de Discord; no lleva el título de la otra ventana.
    hwnd_ = CreateWindowExW(ex, kClass, Tx(S::MirrorTitle), style, work.right - w - m, work.bottom - h - m, w, h,
                            nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        Log("CreateWindowEx(espejo) falló: %lu", GetLastError());
        return false;
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    if (FAILED(DwmRegisterThumbnail(hwnd_, src_, &thumb_))) {
        Log("DwmRegisterThumbnail falló");
        return false;
    }
    // Avisos de la otra ventana, sin sondear: se mueve o cambia de tamaño; se minimiza, vuelve o se cierra.
    DWORD pid = 0, tid = GetWindowThreadProcessId(src_, &pid);
    hookMove_ = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, OnEvent, pid, tid,
                                WINEVENT_OUTOFCONTEXT);
    hookEnd_ = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_OBJECT_DESTROY, nullptr, OnEvent, pid, tid,
                               WINEVENT_OUTOFCONTEXT);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    Update();
    Log("Ventana espejo abierta");
    return true;
}

void Mirror::Rebind() {
    if (annot_) DwmUnregisterThumbnail(annot_);
    annot_ = nullptr;
    annotOf_ = nullptr;
    surface_ = -1;
    Update();
}

void Mirror::Update() {
    if (!hwnd_) return;
    if (!IsWindow(src_)) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
    minimized_ = IsIconic(src_) != FALSE;
    RECT cr;
    GetClientRect(hwnd_, &cr);
    RECT wr, f = FrameOf(src_);
    GetWindowRect(src_, &wr);
    int fw = std::max(1L, f.right - f.left), fh = std::max(1L, f.bottom - f.top);
    k_ = std::min((float)cr.right / fw, (float)cr.bottom / fh);
    int dw = (int)std::lround(fw * k_), dh = (int)std::lround(fh * k_);
    dest_ = {(cr.right - dw) / 2, (cr.bottom - dh) / 2, (cr.right - dw) / 2 + dw, (cr.bottom - dh) / 2 + dh};
    if (thumb_) {
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE | DWM_TNP_SOURCECLIENTAREAONLY;
        p.rcDestination = dest_;
        p.rcSource = {f.left - wr.left, f.top - wr.top, f.right - wr.left, f.bottom - wr.top};
        p.fVisible = !minimized_;
        p.fSourceClientAreaOnly = FALSE;
        DwmUpdateThumbnailProperties(thumb_, &p);
    }
    // Encima, el lienzo del monitor donde está la ventana, recortado a su marco y a la misma escala.
    int surface = -1;
    Canvas* c = minimized_ ? nullptr : g_app.CanvasOn(MonitorFromRect(&f, MONITOR_DEFAULTTONEAREST), &surface);
    HWND canvas = c ? c->Hwnd() : nullptr;
    if (canvas != annotOf_) {
        if (annot_) DwmUnregisterThumbnail(annot_);
        annot_ = nullptr;
        annotOf_ = nullptr;
        // Se registra después que la de la ventana: queda encima.
        if (canvas && SUCCEEDED(DwmRegisterThumbnail(hwnd_, canvas, &annot_))) annotOf_ = canvas;
        else if (canvas) Log("DwmRegisterThumbnail(lienzo) falló");
    }
    int was = surface_;
    surface_ = annot_ ? surface : -1;
    if (annot_) {
        RECT mr = c->Rect(), in{};
        DWM_THUMBNAIL_PROPERTIES p{};
        p.dwFlags = DWM_TNP_VISIBLE;
        p.fVisible = IntersectRect(&in, &f, &mr);
        if (p.fVisible) {  // solo la parte de la ventana que cae en este monitor
            p.dwFlags |= DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE;
            p.rcSource = {in.left - mr.left, in.top - mr.top, in.right - mr.left, in.bottom - mr.top};
            p.rcDestination = {dest_.left + (LONG)std::lround((in.left - f.left) * k_),
                               dest_.top + (LONG)std::lround((in.top - f.top) * k_),
                               dest_.left + (LONG)std::lround((in.right - f.left) * k_),
                               dest_.top + (LONG)std::lround((in.bottom - f.top) * k_)};
        }
        DwmUpdateThumbnailProperties(annot_, &p);
    }
    if (was != surface_) g_app.MirrorSurfaceChanged();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Mirror::SetClientSize(int w, int h) {
    RECT r = {0, 0, w, h};
    AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(hwnd_, GWL_EXSTYLE),
                             GetDpiForWindow(hwnd_));
    SetWindowPos(hwnd_, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Mirror::Paint(HDC dc) {
    RECT cr;
    GetClientRect(hwnd_, &cr);
    HBRUSH b = CreateSolidBrush(kLetterbox);
    FillRect(dc, &cr, b);
    DeleteObject(b);
    if (minimized_) {
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(200, 200, 200));
        HFONT font = CreateFontW(-MulDiv(14, (int)GetDpiForWindow(hwnd_), 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ old = SelectObject(dc, font);
        std::wstring t = Tx(S::MirrorMinimized);
        DrawTextW(dc, t.c_str(), -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old);
        DeleteObject(font);
    }
}

void CALLBACK Mirror::OnEvent(HWINEVENTHOOK, DWORD event, HWND h, LONG obj, LONG child, DWORD, DWORD) {
    Mirror* self = g_mirror;
    if (!self || h != self->src_ || obj != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (event == EVENT_OBJECT_DESTROY) {
        g_app.MirrorSourceClosed();
        return;
    }
    if (event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_SYSTEM_MINIMIZESTART || event == EVENT_SYSTEM_MINIMIZEEND)
        self->Update();
}

LRESULT CALLBACK Mirror::Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (Mirror*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self || self->hwnd_ != h) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_SIZE:
        self->Update();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        self->Paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED: {
        auto* r = (RECT*)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:
        PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 3, 0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
