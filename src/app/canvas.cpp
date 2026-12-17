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
    if (!screen_.fixed.Create(annot_.get(), w, h, false) || !screen_.temporal.Create(annot_.get(), w, h, true) ||
        !screen_.censor.Create(root_.get(), w, h, false))
        return false;
    HR(dev->CreateVisual(spaceRoot_.put()));  // vacío hasta que se abre un espacio
    HR(root_->AddVisual(spaceRoot_.get(), FALSE, nullptr));
    if (!live_.Create(root_.get(), w, h, false)) return false;
    HR(dev->CreateVisual(focusRoot_.put()));
    HR(root_->AddVisual(focusRoot_.get(), FALSE, nullptr));
    if (!laser_.Create(root_.get(), w, h, false)) return false;
    HR(dev->CreateVisual(pointerRoot_.put()));  // aros de los clics y halo (vacío hasta que hacen falta)
    HR(root_->AddVisual(pointerRoot_.get(), FALSE, nullptr));
    if (!keys_.Create(root_.get(), w, h, true) || !clock_.Create(root_.get(), w, h, true)) return false;
    SetAnnotationsHidden(annotationsHidden);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    Raise();
    return true;
}

void Canvas::Destroy() {
    LeaveSpace();
    screen_.fixed.Release();
    screen_.temporal.Release();
    screen_.censor.Release();
    live_.Release();
    laser_.Release();
    keys_.Release();
    clock_.Release();
    spaceRoot_.reset();
    for (auto& r : focusRect_) r.reset();
    for (int i = 0; i < kRings; ++i) {
        ring_[i].reset();
        ringEffect_[i].reset();
        ringScale_[i].reset();
    }
    ringSurf_[0].reset();
    ringSurf_[1].reset();
    halo_.reset();
    haloSurf_.reset();
    pointerRoot_.reset();
    haloOn_ = false;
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
    hidden_ = hidden;
    UpdateAnnotOpacity();
}

void Canvas::UpdateAnnotOpacity() {
    // En la pizarra no se ven las anotaciones de la pantalla (las suyas sí, salvo al ocultar).
    if (annotEffect_) annotEffect_->SetOpacity(hidden_ || boardOn_ ? 0.f : 1.f);
    if (spaceAnnotEffect_) spaceAnnotEffect_->SetOpacity(hidden_ ? 0.f : 1.f);
}

void Canvas::Raise() { SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }

Layer& Canvas::Pick(LayerId id) {
    LayerSet& set = Active();
    return id == LayerId::Censor ? set.censor : id == LayerId::Temporal ? set.temporal : set.fixed;
}

RECT Canvas::ScreenRect(Box b) const { return ToRect(inSpace_ ? core::Inflate(view_.BoxToScreen(b), 1) : b); }

void Canvas::ApplyView(ID2D1DeviceContext* dc) const {
    if (!inSpace_) return;
    D2D1_MATRIX_3X2_F t;
    dc->GetTransform(&t);
    dc->SetTransform(D2D1::Matrix3x2F::Translation(-view_.offset.x, -view_.offset.y) *
                     D2D1::Matrix3x2F::Scale(view_.zoom, view_.zoom) * t);
}

void Canvas::Redraw(LayerId id, Box box, const core::Scene& scene) {
    Layer& layer = Pick(id);
    int match = inSpace_ ? spaceMatch_ : surface_;
    bool any = false;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == match && core::LayerOf(s) == id) {
            any = true;
            break;
        }
    if (!any) {  // la capa se ha quedado vacía: se libera entera
        layer.Trim();
        return;
    }
    ID2D1DeviceContext* dc = layer.Begin(ScreenRect(box));
    if (!dc) return;
    ApplyView(dc);
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == match && core::LayerOf(s) == id && core::Intersects(core::StrokeBounds(s), box))
            DrawStroke(dc, s);
    layer.End();
}

void Canvas::RedrawAll(const core::Scene& scene) {
    Box boxes[3];
    int match = inSpace_ ? spaceMatch_ : surface_;
    for (const core::Stroke& s : scene.Strokes())
        if (s.surface == match) {
            Box& b = boxes[(int)core::LayerOf(s)];
            b = core::Union(b, core::StrokeBounds(s));
        }
    LayerSet& set = Active();
    set.fixed.Trim();
    set.temporal.Trim();
    set.censor.Trim();
    for (int i = 0; i < 3; ++i)
        if (!boxes[i].Empty()) Redraw((LayerId)i, boxes[i], scene);
}

void Canvas::DrawLive(Box dirty, const PaintFn& paint) {
    ID2D1DeviceContext* dc = live_.Begin(ScreenRect(dirty));
    if (!dc) return;
    ApplyView(dc);
    paint(dc);
    live_.End();
}

void Canvas::ClearLive() { live_.Trim(); }
void Canvas::ClearTemporal() { Active().temporal.Trim(); }
void Canvas::FadeTemporal(float from, double seconds) { Active().temporal.AnimateOpacity(from, seconds); }
void Canvas::ResetTemporalOpacity() { Active().temporal.SetOpacity(1.f); }

void Canvas::DrawKeys(Box dirty, const PaintFn& paint, double hold, double fade) {
    ID2D1DeviceContext* dc = keys_.Begin(ToRect(dirty));
    if (!dc) return;
    paint(dc);
    keys_.End();
    keys_.Flash(hold, fade);
}

void Canvas::ClearKeys() { keys_.Trim(); }

void Canvas::DrawLaser(Box dirty, const PaintFn& paint) {
    ID2D1DeviceContext* dc = laser_.Begin(ToRect(dirty));
    if (!dc) return;
    paint(dc);
    laser_.End();
}

void Canvas::ClearLaser() { laser_.Trim(); }

// ---------------------------------------------------------------- cuenta atrás

void Canvas::DrawClock(Box dirty, const PaintFn& paint) {
    clock_.SetOpacity(1.f);
    ID2D1DeviceContext* dc = clock_.Begin(ToRect(dirty));
    if (!dc) return;
    paint(dc);
    clock_.End();
}

void Canvas::ClearClock() {
    clock_.Trim();
    clock_.SetOpacity(1.f);
}

void Canvas::BlinkClock(double seconds) { clock_.Blink(seconds); }

void Canvas::SetClockVisible(bool on) { clock_.SetOpacity(on ? 1.f : 0.f); }

// ---------------------------------------------------------------- espacio: pizarra e imagen congelada

bool Canvas::EnterSpace(int match) {
    if (inSpace_) LeaveSpace();
    else DropBackdrop();  // quedaba la salida animada de un zoom
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    int w = Width(), h = Height();
    if (!spaceFactory_) HR(dev->CreateSurfaceFactory(g_gfx.d2dev.get(), spaceFactory_.put()));
    HR(dev->CreateVisual(backdrop_.put()));
    HR(spaceRoot_->AddVisual(backdrop_.get(), FALSE, nullptr));
    HR(dev->CreateVisual(spaceAnnot_.put()));
    HR(dev->CreateEffectGroup(spaceAnnotEffect_.put()));
    HR(spaceAnnot_->SetEffect(spaceAnnotEffect_.get()));
    HR(spaceRoot_->AddVisual(spaceAnnot_.get(), FALSE, nullptr));
    IDCompositionSurfaceFactory* f = spaceFactory_.get();
    if (!space_.fixed.Create(spaceAnnot_.get(), w, h, false, f) || !space_.temporal.Create(spaceAnnot_.get(), w, h, true, f) ||
        !space_.censor.Create(spaceRoot_.get(), w, h, false, f))
        return false;
    inSpace_ = true;
    spaceMatch_ = match;
    view_ = {};
    UpdateAnnotOpacity();
    return true;
}

void Canvas::ClearBackdrop() {
    if (backdrop_) backdrop_->RemoveAllVisuals();
    backdropVisuals_.clear();
    bgDot_.reset();
    gridDot_.reset();
    imageCensor_.Release();
    imageVisual_.reset();
    imageTransform_.reset();
    imageScale_.reset();
    imageMove_.reset();
    imageRoot_.reset();
    imageSurf_.reset();  // la imagen congelada se libera aquí
    boardOn_ = false;
}

void Canvas::LeaveSpace(bool keepImage) {
    if (!spaceRoot_) return;
    if (spaceAnnot_) spaceRoot_->RemoveVisual(spaceAnnot_.get());
    space_.censor.RemoveFrom(spaceRoot_.get());
    space_.fixed.Release();
    space_.temporal.Release();
    space_.censor.Release();
    spaceAnnot_.reset();
    spaceAnnotEffect_.reset();
    inSpace_ = false;
    view_ = {};
    if (!keepImage) DropBackdrop();
    UpdateAnnotOpacity();
}

void Canvas::DropBackdrop() {
    if (!spaceRoot_ || inSpace_) return;
    ClearBackdrop();
    spaceRoot_->RemoveAllVisuals();
    backdrop_.reset();
    spaceFactory_.reset();  // con ella se va la memoria de la imagen y de lo dibujado en el espacio
    UpdateAnnotOpacity();
}

// Resaltar clics: ámbar el izquierdo, azul el derecho; halo amarillo.
const uint32_t kRingLeft = 0xFFFFB300, kRingRight = 0xFF2F9BFF, kHaloColor = 0xFFFFE14D;

static bool FillDot(IDCompositionSurface* s, uint32_t argb) {
    ID2D1DeviceContext* dc = nullptr;
    POINT off{};
    if (!CheckDevice(s->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), (void**)&dc, &off), "Punto BeginDraw")) return false;
    // Color sin premultiplicar: Clear ya lo premultiplica para la superficie.
    dc->Clear(D2D1::ColorF(((argb >> 16) & 255) / 255.f, ((argb >> 8) & 255) / 255.f, (argb & 255) / 255.f,
                           ((argb >> 24) & 255) / 255.f));
    dc->Release();
    return CheckDevice(s->EndDraw(), "Punto EndDraw");
}

bool Canvas::SetBoard(uint32_t background, uint32_t gridColor, float gridStep, float gridWidth) {
    if (!inSpace_) return false;
    ClearBackdrop();
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    int w = Width(), h = Height();
    // Un píxel estirado para el fondo y otro para cada línea: la pizarra apenas gasta memoria.
    HR(dev->CreateSurface(1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, bgDot_.put()));
    if (!FillDot(bgDot_.get(), background)) return false;
    auto add = [&](IDCompositionSurface* dot, float x, float y, float sw, float sh) -> bool {
        Com<IDCompositionVisual2> v;
        HR(dev->CreateVisual(v.put()));
        HR(v->SetContent(dot));
        HR(v->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR));
        HR(v->SetTransform(D2D1::Matrix3x2F::Scale(sw, sh) * D2D1::Matrix3x2F::Translation(x, y)));
        HR(backdrop_->AddVisual(v.get(), FALSE, nullptr));
        backdropVisuals_.push_back(std::move(v));
        return true;
    };
    if (!add(bgDot_.get(), 0, 0, (float)w, (float)h)) return false;
    if (gridStep >= 4) {
        HR(dev->CreateSurface(1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, gridDot_.put()));
        if (!FillDot(gridDot_.get(), gridColor)) return false;
        float lw = std::max(1.f, std::round(gridWidth));
        // Cuadrícula centrada: el mismo margen a los dos lados.
        float x0 = std::fmod((w - std::floor(w / gridStep) * gridStep) / 2, gridStep);
        float y0 = std::fmod((h - std::floor(h / gridStep) * gridStep) / 2, gridStep);
        for (float x = x0; x < w; x += gridStep)
            if (!add(gridDot_.get(), std::round(x), 0, lw, (float)h)) return false;
        for (float y = y0; y < h; y += gridStep)
            if (!add(gridDot_.get(), 0, std::round(y), (float)w, lw)) return false;
    }
    boardOn_ = true;
    UpdateAnnotOpacity();
    return true;
}

bool Canvas::SetImage(uint32_t* px, int w, int h, const std::vector<core::Stroke>& censors) {
    if (!inSpace_) return false;
    ClearBackdrop();
    // Primero, la censura opaca en los propios píxeles (con un píxel de margen).
    for (const core::Stroke& c : censors) {
        Box b = core::Inflate(core::StrokeBounds(c), 1);
        int l = std::clamp((int)std::floor(b.l), 0, w), r = std::clamp((int)std::ceil(b.r), 0, w);
        int t = std::clamp((int)std::floor(b.t), 0, h), bt = std::clamp((int)std::ceil(b.b), 0, h);
        for (int y = t; y < bt; ++y)
            for (int x = l; x < r; ++x) px[(size_t)y * w + x] = kCensorBase;
    }
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    if (!spaceFactory_) return false;
    HR(spaceFactory_->CreateSurface(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, imageSurf_.put()));
    {
        // Se copia directamente a la textura de la superficie: sin un mapa de bits intermedio en la gráfica.
        Com<IDXGISurface> ds;
        POINT off{};
        if (!CheckDevice(imageSurf_->BeginDraw(nullptr, __uuidof(IDXGISurface), (void**)ds.put(), &off), "Imagen BeginDraw"))
            return false;
        Com<ID3D11Texture2D> tex;
        Com<ID3D11DeviceContext> ctx;
        g_gfx.d3d->GetImmediateContext(ctx.put());
        if (FAILED(ds.as(tex)) || !ctx) {
            imageSurf_->EndDraw();
            Log("La superficie de la imagen no es una textura");
            return false;
        }
        // Por franjas a través de una textura intermedia pequeña y propia: UpdateSubresource de toda la imagen
        // deja al controlador con un búfer de su tamaño que no devuelve.
        constexpr int kBand = 64;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = (UINT)w;
        td.Height = (UINT)std::min(kBand, h);
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        Com<ID3D11Texture2D> up;
        if (FAILED(g_gfx.d3d->CreateTexture2D(&td, nullptr, up.put()))) {
            imageSurf_->EndDraw();
            Log("No se pudo preparar la subida de la imagen");
            return false;
        }
        for (int y = 0; y < h; y += kBand) {
            int bh = std::min(kBand, h - y);
            D3D11_MAPPED_SUBRESOURCE mp;
            if (FAILED(ctx->Map(up.get(), 0, D3D11_MAP_WRITE, 0, &mp))) {  // espera a que la gráfica copie la anterior
                imageSurf_->EndDraw();
                Log("No se pudo subir la imagen");
                return false;
            }
            for (int r = 0; r < bh; ++r) memcpy((BYTE*)mp.pData + (size_t)r * mp.RowPitch, px + (size_t)(y + r) * w, (size_t)w * 4);
            ctx->Unmap(up.get(), 0);
            D3D11_BOX box{0, 0, 0, (UINT)w, (UINT)bh, 1};
            ctx->CopySubresourceRegion(tex.get(), 0, (UINT)off.x, (UINT)(off.y + y), 0, up.get(), 0, &box);
        }
        ds.reset();
        HR(imageSurf_->EndDraw());
    }
    HR(dev->CreateVisual(imageRoot_.put()));
    HR(dev->CreateVisual(imageVisual_.put()));
    HR(imageVisual_->SetContent(imageSurf_.get()));
    HR(imageRoot_->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR));
    HR(imageRoot_->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD));
    HR(imageRoot_->AddVisual(imageVisual_.get(), FALSE, nullptr));
    // Encima, la censura con su aspecto de siempre (rayas), que se amplía con la imagen.
    if (!censors.empty()) {
        if (!imageCensor_.Create(imageRoot_.get(), w, h, false, spaceFactory_.get())) return false;
        Box all;
        for (const core::Stroke& c : censors) all = core::Union(all, core::StrokeBounds(c));
        if (ID2D1DeviceContext* dc = imageCensor_.Begin(ToRect(core::Inflate(all, 1)))) {
            for (const core::Stroke& c : censors) DrawStroke(dc, c);
            imageCensor_.End();
        }
    }
    HR(dev->CreateScaleTransform(imageScale_.put()));
    HR(dev->CreateTranslateTransform(imageMove_.put()));
    IDCompositionTransform* parts[2] = {imageScale_.get(), imageMove_.get()};
    HR(dev->CreateTransformGroup(parts, 2, imageTransform_.put()));
    HR(imageRoot_->SetTransform(imageTransform_.get()));
    HR(backdrop_->AddVisual(imageRoot_.get(), FALSE, nullptr));
    SetImageView({}, nullptr, 0);
    return true;
}

void Canvas::SetImageView(const core::ZoomView& v, const core::ZoomView* from, double seconds) {
    if (!imageScale_) return;
    // pantalla = imagen * z - offset * z
    float z1 = v.zoom, x1 = -v.offset.x * v.zoom, y1 = -v.offset.y * v.zoom;
    Com<IDCompositionAnimation> az, ax, ay;
    if (from && seconds > 0 && SUCCEEDED(g_gfx.dcomp->CreateAnimation(az.put())) &&
        SUCCEEDED(g_gfx.dcomp->CreateAnimation(ax.put())) && SUCCEEDED(g_gfx.dcomp->CreateAnimation(ay.put()))) {
        // Las tres con la misma curva (frenando al final): la imagen se amplía sin desviarse.
        auto curve = [&](IDCompositionAnimation* a, float v0, float v1) {
            float d = v1 - v0, T = (float)seconds;
            a->AddCubic(0, v0, 3 * d / T, -3 * d / (T * T), d / (T * T * T));
            a->End(seconds, v1);
        };
        float z0 = from->zoom;
        curve(az.get(), z0, z1);
        curve(ax.get(), -from->offset.x * z0, x1);
        curve(ay.get(), -from->offset.y * z0, y1);
        imageScale_->SetScaleX(az.get());
        imageScale_->SetScaleY(az.get());
        imageMove_->SetOffsetX(ax.get());
        imageMove_->SetOffsetY(ay.get());
        return;
    }
    imageScale_->SetScaleX(z1);
    imageScale_->SetScaleY(z1);
    imageMove_->SetOffsetX(x1);
    imageMove_->SetOffsetY(y1);
}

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

// ---------------------------------------------------------------- resaltar clics y cursor

namespace {
// Superficie de size x size pintada una vez con `paint` (coordenadas 0..size).
bool PaintedSurface(int size, const PaintFn& paint, Com<IDCompositionSurface>* out) {
    out->reset();
    HR(g_gfx.dcomp->CreateSurface(size, size, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, out->put()));
    ID2D1DeviceContext* dc = nullptr;
    POINT off{};
    if (!CheckDevice((*out)->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), (void**)&dc, &off), "Aro BeginDraw")) return false;
    dc->SetDpi(96, 96);
    dc->SetTransform(D2D1::Matrix3x2F::Translation((float)off.x, (float)off.y));
    dc->Clear(D2D1::ColorF(0, 0, 0, 0));
    paint(dc);
    dc->Release();
    return CheckDevice((*out)->EndDraw(), "Aro EndDraw");
}

D2D1_COLOR_F Argb(uint32_t c, float a) {
    return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a);
}
}  // namespace

bool Canvas::CreatePointerVisuals() {
    if (ringSurf_[0]) return true;
    // Tamaños de referencia a 720p: aro de 26 px de radio con trazo de 3,5; halo de 30 px de radio.
    float k = Height() / 720.f;
    ringSize_ = (int)std::ceil(2 * 30 * k);
    haloSize_ = (int)std::ceil(2 * 30 * k);
    for (int i = 0; i < 2; ++i) {
        uint32_t color = i ? kRingRight : kRingLeft;
        float n = (float)ringSize_;
        if (!PaintedSurface(ringSize_,
                            [&](ID2D1DeviceContext* dc) {
                                Com<ID2D1SolidColorBrush> dark, b;
                                dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.45f), dark.put());
                                dc->CreateSolidColorBrush(Argb(color, 1), b.put());
                                D2D1_ELLIPSE e = D2D1::Ellipse({n / 2, n / 2}, 26 * k, 26 * k);
                                dc->DrawEllipse(e, dark.get(), 6.5f * k);  // borde oscuro: se ve sobre fondo claro
                                dc->DrawEllipse(e, b.get(), 3.5f * k);
                            },
                            &ringSurf_[i]))
            return false;
    }
    float hn = (float)haloSize_;
    if (!PaintedSurface(haloSize_,
                        [&](ID2D1DeviceContext* dc) {
                            D2D1_GRADIENT_STOP stops[3] = {{0, Argb(kHaloColor, 0.42f)},
                                                           {0.7f, Argb(kHaloColor, 0.32f)},
                                                           {1, Argb(kHaloColor, 0)}};
                            Com<ID2D1GradientStopCollection> sc;
                            Com<ID2D1RadialGradientBrush> b;
                            dc->CreateGradientStopCollection(stops, 3, sc.put());
                            dc->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({hn / 2, hn / 2}, {0, 0}, hn / 2,
                                                                                              hn / 2),
                                                          sc.get(), b.put());
                            dc->FillEllipse(D2D1::Ellipse({hn / 2, hn / 2}, hn / 2, hn / 2), b.get());
                        },
                        &haloSurf_))
        return false;
    IDCompositionDesktopDevice* dev = g_gfx.dcomp.get();
    HR(dev->CreateVisual(halo_.put()));  // debajo de los aros
    HR(pointerRoot_->AddVisual(halo_.get(), FALSE, nullptr));
    for (int i = 0; i < kRings; ++i) {
        HR(dev->CreateVisual(ring_[i].put()));
        HR(dev->CreateEffectGroup(ringEffect_[i].put()));
        HR(dev->CreateScaleTransform(ringScale_[i].put()));
        HR(ringScale_[i]->SetCenterX(ringSize_ / 2.f));
        HR(ringScale_[i]->SetCenterY(ringSize_ / 2.f));
        HR(ring_[i]->SetEffect(ringEffect_[i].get()));
        HR(ring_[i]->SetTransform(ringScale_[i].get()));
        HR(ringEffect_[i]->SetOpacity(0.f));
        HR(pointerRoot_->AddVisual(ring_[i].get(), FALSE, nullptr));
    }
    return true;
}

bool Canvas::Ring(core::Pt c, bool right) {
    if (!CreatePointerVisuals()) return false;
    int i = nextRing_;
    nextRing_ = (nextRing_ + 1) % kRings;
    IDCompositionVisual2* v = ring_[i].get();
    HR(v->SetContent(ringSurf_[right ? 1 : 0].get()));
    HR(v->SetOffsetX(std::round(c.x - ringSize_ / 2.f)));
    HR(v->SetOffsetY(std::round(c.y - ringSize_ / 2.f)));
    // Crece de 0,35 a 1 frenando (2u - u²) y se apaga: lo anima DWM. Al acabar queda transparente.
    constexpr double T = 0.5;
    constexpr float s0 = 0.35f;
    Com<IDCompositionAnimation> grow, fade;
    HR(g_gfx.dcomp->CreateAnimation(grow.put()));
    HR(g_gfx.dcomp->CreateAnimation(fade.put()));
    HR(grow->AddCubic(0, s0, (float)(2 * (1 - s0) / T), (float)(-(1 - s0) / (T * T)), 0));
    HR(grow->End(T, 1.f));
    HR(fade->AddCubic(0, 1.f, 0, 0, 0));
    HR(fade->AddCubic(T * 0.4, 1.f, (float)(-1 / (T * 0.6)), 0, 0));
    HR(fade->End(T, 0.f));
    HR(ringScale_[i]->SetScaleX(grow.get()));
    HR(ringScale_[i]->SetScaleY(grow.get()));
    HR(ringEffect_[i]->SetOpacity(fade.get()));
    return true;
}

bool Canvas::ShowHalo(core::Pt c) {
    if (!CreatePointerVisuals()) return false;
    if (!haloOn_) HR(halo_->SetContent(haloSurf_.get()));
    haloOn_ = true;
    HR(halo_->SetOffsetX(std::round(c.x - haloSize_ / 2.f)));
    HR(halo_->SetOffsetY(std::round(c.y - haloSize_ / 2.f)));
    return true;
}

void Canvas::HideHalo() {
    if (!haloOn_) return;
    haloOn_ = false;
    if (halo_) halo_->SetContent(nullptr);
}

// ---------------------------------------------------------------- entrada

// Presión del lápiz al apoyarlo (0..1); -1 si no es un lápiz o no da presión.
static float PenPressure(UINT32 id, const POINTER_INFO& pi) {
    POINTER_PEN_INFO pen{};
    if (pi.pointerType != PT_PEN || !GetPointerPenInfo(id, &pen) || !(pen.penMask & PEN_MASK_PRESSURE)) return -1;
    return pen.pressure / 1024.f;
}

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
        g_app.PointerDown(this, local, PenPressure(id, pi));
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
        // Lápiz digital: la presión de cada punto del historial, en el mismo orden.
        std::vector<float> pressure;
        if (pi.pointerType == PT_PEN) {
            std::vector<POINTER_PEN_INFO> pens(hist.size());
            UINT32 np = (UINT32)pens.size();
            bool ok = np > 1 ? GetPointerPenInfoHistory(id, &np, pens.data()) && np == hist.size()
                             : GetPointerPenInfo(id, pens.data()) != FALSE;
            if (ok)
                for (auto it = pens.rbegin(); it != pens.rend(); ++it)
                    pressure.push_back(it->penMask & PEN_MASK_PRESSURE ? it->pressure / 1024.f : 0.5f);
        }
        g_app.PointerMove(this, pts, pressure.size() == pts.size() ? &pressure : nullptr);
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
    case WM_CLOSE:  // el lienzo no se cierra solo: se cierra la app entera, en orden
        PostMessageW(g_app.MainWindow(), WM_CLOSE, 0, 0);
        return 0;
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
