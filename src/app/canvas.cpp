#include "app/canvas.h"

#include <d2d1_1helper.h>

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/render.h"

using core::Box;
using core::LayerId;

static RECT ToRect(Box b) {
    return {(LONG)std::floor(b.l), (LONG)std::floor(b.t), (LONG)std::ceil(b.r), (LONG)std::ceil(b.b)};
}

static const wchar_t kClass[] = L"PizarraLienzo";
constexpr float kFocusDim = 0.62f;  // oscuridad fuera del foco

bool Canvas::Create(int surface, RECT rc, bool annotationsHidden) {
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
    int w = Width(), h = Height();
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
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    HR(dev->CreateTargetForHwnd(hwnd_, TRUE, target_.put()));
    HR(dev->CreateVisual(root_.put()));
    HR(target_->SetRoot(root_.get()));
    HR(dev->CreateVisual(annot_.put()));
    HR(dev->CreateEffectGroup(annotEffect_.put()));
    HR(annot_->SetEffect(annotEffect_.get()));
    HR(root_->AddVisual(annot_.get(), FALSE, nullptr));
    if (!fixed_.Create(annot_.get(), w, h, false) || !temporal_.Create(annot_.get(), w, h, true) ||
        !live_.Create(annot_.get(), w, h, false) || !censor_.Create(root_.get(), w, h, false))
        return false;
    HR(dev->CreateVisual(focusRoot_.put()));
    HR(root_->AddVisual(focusRoot_.get(), FALSE, nullptr));
    if (!laser_.Create(root_.get(), w, h, false)) return false;
    SetAnnotationsHidden(annotationsHidden);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    Raise();
    return true;
}

void Canvas::Destroy() {
    fixed_.Release();
    temporal_.Release();
    live_.Release();
    censor_.Release();
    laser_.Release();
    for (auto& r : focusRect_) r.reset();
    focusHole_.reset();
    focusHoleSurf_.reset();
    focusDot_.reset();
    focusRoot_.reset();
    annotEffect_.reset();
    annot_.reset();
    root_.reset();
    target_.reset();
    focusOn_ = false;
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

void Canvas::SetAnnotationsHidden(bool hidden) {
    if (annotEffect_) annotEffect_->SetOpacity(hidden ? 0.f : 1.f);
}

void Canvas::Raise() { SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }

void Canvas::Redraw(LayerId id, Box box, const core::Scene& scene) {
    Layer& layer = id == LayerId::Censor ? censor_ : id == LayerId::Temporal ? temporal_ : fixed_;
    bool any = false;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == surface_ && core::LayerOf(s) == id) {
            any = true;
            break;
        }
    if (!any) {  // la capa se ha quedado vacía: se libera entera
        layer.Trim();
        return;
    }
    ID2D1DeviceContext* dc = layer.Begin(ToRect(box));
    if (!dc) return;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == surface_ && core::LayerOf(s) == id && core::Intersects(core::StrokeBounds(s), box))
            DrawStroke(dc, s);
    layer.End();
}

void Canvas::RedrawAll(const core::Scene& scene) {
    Box boxes[3];
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == surface_) {
            Box& b = boxes[(int)core::LayerOf(s)];
            b = core::Union(b, core::StrokeBounds(s));
        }
    fixed_.Trim();
    temporal_.Trim();
    censor_.Trim();
    for (int i = 0; i < 3; ++i)
        if (!boxes[i].Empty()) Redraw((LayerId)i, boxes[i], scene);
}

void Canvas::DrawLive(Box dirty, const PaintFn& paint) {
    ID2D1DeviceContext* dc = live_.Begin(ToRect(dirty));
    if (!dc) return;
    paint(dc);
    live_.End();
}

void Canvas::ClearLive() { live_.Trim(); }
void Canvas::ClearTemporal() { temporal_.Trim(); }
void Canvas::FadeTemporal(float from, double seconds) { temporal_.AnimateOpacity(from, seconds); }
void Canvas::ResetTemporalOpacity() { temporal_.SetOpacity(1.f); }

void Canvas::DrawLaser(Box dirty, const PaintFn& paint) {
    ID2D1DeviceContext* dc = laser_.Begin(ToRect(dirty));
    if (!dc) return;
    paint(dc);
    laser_.End();
}

void Canvas::ClearLaser() { laser_.Trim(); }

// ---------------------------------------------------------------- foco

bool Canvas::CreateFocusVisuals() {
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    // Un píxel oscuro que se estira: los rectángulos no gastan memoria.
    HR(dev->CreateSurface(1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, focusDot_.put()));
    ID2D1DeviceContext* dc = nullptr;
    POINT off{};
    if (!CheckDevice(focusDot_->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), (void**)&dc, &off), "Foco BeginDraw"))
        return false;
    dc->Clear(D2D1::ColorF(0, 0, 0, kFocusDim));
    dc->Release();
    HR(focusDot_->EndDraw());
    for (auto& r : focusRect_) {
        HR(dev->CreateVisual(r.put()));
        HR(r->SetContent(focusDot_.get()));
        HR(r->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR));
        HR(focusRoot_->AddVisual(r.get(), FALSE, nullptr));
    }
    HR(dev->CreateVisual(focusHole_.put()));
    HR(focusRoot_->AddVisual(focusHole_.get(), FALSE, nullptr));
    return true;
}

bool Canvas::ShowFocus(bool rectShape, float w, float h) {
    if (!focusDot_ && !CreateFocusVisuals()) return false;
    int hw = (int)std::ceil(w), hh = (int)std::ceil(h);
    if (!focusHoleSurf_ || hw != holeW_ || hh != holeH_ || rectShape != focusRectShape_) {
        holeW_ = hw;
        holeH_ = hh;
        focusRectShape_ = rectShape;
        focusHoleSurf_.reset();
        HR(g_gfx.dcomp->CreateSurface(hw, hh, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                      focusHoleSurf_.put()));
        ID2D1DeviceContext* dc = nullptr;
        POINT off{};
        if (!CheckDevice(focusHoleSurf_->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), (void**)&dc, &off),
                         "Hueco BeginDraw"))
            return false;
        dc->SetDpi(96, 96);
        dc->SetTransform(D2D1::Matrix3x2F::Translation((float)off.x, (float)off.y));
        dc->Clear(D2D1::ColorF(0, 0, 0, 0));
        // Rectángulo oscuro menos la forma del hueco, con el borde suavizado.
        Com<ID2D1RectangleGeometry> all;
        Com<ID2D1Geometry> hole;
        g_gfx.d2f->CreateRectangleGeometry(D2D1::RectF(0, 0, (float)hw, (float)hh), all.put());
        if (rectShape) {
            Com<ID2D1RoundedRectangleGeometry> rr;
            float r = std::min(hw, hh) * 0.08f;
            g_gfx.d2f->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(0, 0, (float)hw, (float)hh), r, r),
                                                      rr.put());
            rr.as(hole);
        } else {
            Com<ID2D1EllipseGeometry> el;
            g_gfx.d2f->CreateEllipseGeometry(D2D1::Ellipse({hw / 2.f, hh / 2.f}, hw / 2.f, hh / 2.f), el.put());
            el.as(hole);
        }
        Com<ID2D1PathGeometry> cut;
        Com<ID2D1GeometrySink> sink;
        Com<ID2D1SolidColorBrush> brush;
        if (hole && SUCCEEDED(g_gfx.d2f->CreatePathGeometry(cut.put())) && SUCCEEDED(cut->Open(sink.put()))) {
            all->CombineWithGeometry(hole.get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.get());
            sink->Close();
            dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, kFocusDim), brush.put());
            if (brush) dc->FillGeometry(cut.get(), brush.get());
        }
        dc->Release();
        HR(focusHoleSurf_->EndDraw());
        HR(focusHole_->SetContent(focusHoleSurf_.get()));
    }
    focusOn_ = true;
    return true;
}

void Canvas::MoveFocus(core::Pt c) {
    if (!focusOn_) return;
    int W = Width(), H = Height();
    // En píxeles enteros, para que el hueco y los rectángulos encajen sin rendijas.
    int x = (int)std::lround(c.x - holeW_ / 2.f), y = (int)std::lround(c.y - holeH_ / 2.f);
    focusHole_->SetOffsetX((float)x);
    focusHole_->SetOffsetY((float)y);
    auto place = [](IDCompositionVisual2* v, int l, int t, int r, int b) {
        int w = std::max(0, r - l), h = std::max(0, b - t);
        v->SetTransform(D2D1::Matrix3x2F::Scale((float)w, (float)h) * D2D1::Matrix3x2F::Translation((float)l, (float)t));
    };
    int top = std::clamp(y, 0, H), bottom = std::clamp(y + holeH_, 0, H);
    place(focusRect_[0].get(), 0, 0, W, top);
    place(focusRect_[1].get(), 0, bottom, W, H);
    place(focusRect_[2].get(), 0, top, std::clamp(x, 0, W), bottom);
    place(focusRect_[3].get(), std::clamp(x + holeW_, 0, W), top, W, bottom);
}

void Canvas::HideFocus() {
    if (!focusOn_) return;
    focusOn_ = false;
    for (auto& r : focusRect_)
        if (r) r->SetTransform(D2D1::Matrix3x2F::Scale(0, 0));
    if (focusHole_) focusHole_->SetContent(nullptr);
    focusHoleSurf_.reset();
}

// ---------------------------------------------------------------- entrada

LRESULT Canvas::OnPointer(UINT m, WPARAM w) {
    UINT32 id = GET_POINTERID_WPARAM(w);
    POINTER_INFO pi{};
    if (!GetPointerInfo(id, &pi)) return -1;
    core::Pt local = ToLocal(pi.ptPixelLocation);
    switch (m) {
    case WM_POINTERDOWN:
        if (pi.ButtonChangeType == POINTER_CHANGE_SECONDBUTTON_DOWN && !pointer_) {
            rightDown_ = true;
            g_app.RightDown(this, pi.ptPixelLocation);
            return 0;
        }
        if (pointer_ || !(pi.pointerFlags & POINTER_FLAG_FIRSTBUTTON)) return -1;
        pointer_ = id;  // los punteros ya quedan capturados por la ventana donde se pulsan
        g_app.PointerDown(this, local);
        return 0;
    case WM_POINTERUPDATE: {
        if (rightDown_) {
            g_app.RightMove(pi.ptPixelLocation);
            return 0;
        }
        if (id != pointer_) {
            g_app.PointerHover(this, local);
            return 0;
        }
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
        if (rightDown_ && pi.ButtonChangeType == POINTER_CHANGE_SECONDBUTTON_UP) {
            rightDown_ = false;
            g_app.RightUp(pi.ptPixelLocation);
            return 0;
        }
        if (id != pointer_) return -1;
        pointer_ = 0;
        // Con movimientos rápidos, el último punto llega solo con el evento de soltar.
        g_app.PointerMove(this, {local});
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
        if (self->rightDown_) {
            self->rightDown_ = false;
            g_app.RightCancel();
        }
        return 0;
    case WM_POINTERLEAVE:
        g_app.PointerLeave(self);
        break;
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
    case WM_SYSKEYDOWN:
        if (g_app.Key((UINT)w)) return 0;
        break;
    case WM_CHAR:
        if (g_app.Char((wchar_t)w)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}
