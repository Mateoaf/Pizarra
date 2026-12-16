#include "app/canvas.h"

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/render.h"

using core::Box;

static RECT ToRect(Box b) {
    return {(LONG)std::floor(b.l), (LONG)std::floor(b.t), (LONG)std::ceil(b.r), (LONG)std::ceil(b.b)};
}

static const wchar_t kClass[] = L"PizarraLienzo";

bool Canvas::Create(int surface, RECT rc, bool hidden) {
    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;
    surface_ = surface;
    rc_ = rc;
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    // Nace en modo ratón: los clics pasan a los otros programas.
    hwnd_ = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                            kClass, L"", WS_POPUP, rc.left, rc.top, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        Log("CreateWindowEx(lienzo) falló: %lu", GetLastError());
        return false;
    }
    SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
    // Sin esto Windows lo trata como un programa a pantalla completa: silencia avisos y baja la barra de tareas.
    SetPropW(hwnd_, L"NonRudeHWND", (HANDLE)TRUE);
    HR(g_gfx.dcomp->CreateTargetForHwnd(hwnd_, TRUE, target_.put()));
    HR(g_gfx.dcomp->CreateVisual(root_.put()));
    HR(target_->SetRoot(root_.get()));
    if (!fixed_.Create(root_.get(), w, h, false) || !temporal_.Create(root_.get(), w, h, true) ||
        !live_.Create(root_.get(), w, h, false))
        return false;
    if (!hidden) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    Raise();
    return true;
}

void Canvas::Destroy() {
    fixed_.Release();
    temporal_.Release();
    live_.Release();
    root_.reset();
    target_.reset();
    if (hwnd_) {
        RemovePropW(hwnd_, L"NonRudeHWND");
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void Canvas::SetDrawMode(bool draw) {
    // Variante B de la fase 0: quitar y poner TRANSPARENT|LAYERED, con SLWA al añadir.
    LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    const LONG_PTR tl = WS_EX_TRANSPARENT | WS_EX_LAYERED;
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, draw ? (ex & ~tl) : (ex | tl));
    if (!draw) SetLayeredWindowAttributes(hwnd_, 0, 255, LWA_ALPHA);
}

void Canvas::SetHidden(bool hidden) { ShowWindow(hwnd_, hidden ? SW_HIDE : SW_SHOWNOACTIVATE); }

void Canvas::Raise() { SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }

void Canvas::Redraw(bool temporal, Box box, const core::Scene& scene) {
    Layer& layer = temporal ? temporal_ : fixed_;
    ID2D1DeviceContext* dc = layer.Begin(ToRect(box));
    if (!dc) return;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == surface_ && s.temporal == temporal && core::Intersects(core::StrokeBounds(s), box)) DrawStroke(dc, s);
    layer.End();
}

void Canvas::RedrawAll(const core::Scene& scene) {
    Box fixedBox, tempBox;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == surface_) {
            Box& b = s.temporal ? tempBox : fixedBox;
            b = core::Union(b, core::StrokeBounds(s));
        }
    fixed_.Trim();
    temporal_.Trim();
    if (!fixedBox.Empty()) Redraw(false, fixedBox, scene);
    if (!tempBox.Empty()) Redraw(true, tempBox, scene);
}

void Canvas::DrawLive(const core::Stroke& s, Box dirty) {
    ID2D1DeviceContext* dc = live_.Begin(ToRect(dirty));
    if (!dc) return;
    DrawStroke(dc, s);
    live_.End();
}

void Canvas::ClearLive() { live_.Trim(); }
void Canvas::ClearTemporal() { temporal_.Trim(); }
void Canvas::FadeTemporal(float from, double seconds) { temporal_.AnimateOpacity(from, seconds); }
void Canvas::ResetTemporalOpacity() { temporal_.SetOpacity(1.f); }

LRESULT Canvas::OnPointer(UINT m, WPARAM w) {
    UINT32 id = GET_POINTERID_WPARAM(w);
    POINTER_INFO pi{};
    if (!GetPointerInfo(id, &pi)) return -1;
    switch (m) {
    case WM_POINTERDOWN:
        if (pointer_ || !(pi.pointerFlags & POINTER_FLAG_FIRSTBUTTON)) return -1;  // botón derecho: fase 2
        pointer_ = id;  // los punteros ya quedan capturados por la ventana donde se pulsan
        g_app.PointerDown(this, ToLocal(pi.ptPixelLocation));
        return 0;
    case WM_POINTERUPDATE: {
        if (id != pointer_) return -1;
        // Windows agrupa los movimientos rápidos: el historial trae todos los puntos, del más nuevo al más viejo.
        std::vector<POINTER_INFO> hist(std::max<UINT32>(1, pi.historyCount));
        UINT32 n = (UINT32)hist.size();
        if (n > 1 && GetPointerInfoHistory(id, &n, hist.data())) {
            hist.resize(n);
        } else {
            hist.assign(1, pi);
        }
        std::vector<core::Pt> pts;
        for (auto it = hist.rbegin(); it != hist.rend(); ++it) pts.push_back(ToLocal(it->ptPixelLocation));
        g_app.PointerMove(this, pts);
        return 0;
    }
    case WM_POINTERUP:
        if (id != pointer_) return -1;
        pointer_ = 0;
        g_app.PointerUp(this);
        return 0;
    }
    return -1;
}

LRESULT CALLBACK Canvas::Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (Canvas*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP: {
        LRESULT r = self->OnPointer(m, w);
        if (r == 0) return 0;
        break;
    }
    case WM_POINTERCAPTURECHANGED:
        if (self->pointer_ && GET_POINTERID_WPARAM(w) == self->pointer_) {
            Log("Trazo interrumpido: el lienzo perdió el puntero");
            self->pointer_ = 0;
            g_app.PointerUp(self);
        }
        return 0;
    case WM_POINTERWHEEL:
    case WM_MOUSEWHEEL:
        g_app.Wheel(GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            SetCursor(g_app.Cursor());
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (g_app.Key((UINT)w)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}
