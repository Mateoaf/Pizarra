// Lienzo de un monitor: ventana transparente encima de todo, hecha de capas de DirectComposition.
// De abajo arriba: anotaciones (fijas, tinta temporal, trazo en curso), censura, foco y láser.
// «Ocultar anotaciones» apaga solo el primer grupo: la censura sigue tapando.
#pragma once
#include <functional>
#include <vector>

#include "app/gfx.h"
#include "core/scene.h"

using PaintFn = std::function<void(ID2D1DeviceContext*)>;

class Canvas {
public:
    bool Create(int surface, RECT monitorRect, bool annotationsHidden);
    void Destroy();

    void SetDrawMode(bool draw);
    void SetAnnotationsHidden(bool hidden);
    void Raise();  // vuelve a ponerse encima de otras ventanas «siempre visibles»

    // Repinta la zona `box` de una capa con los trazos de la escena.
    void Redraw(core::LayerId layer, core::Box box, const core::Scene& scene);
    void RedrawAll(const core::Scene& scene);
    // Capa del trazo en curso (y de la selección, el texto que se escribe...): limpia `dirty` y llama a paint.
    void DrawLive(core::Box dirty, const PaintFn& paint);
    void ClearLive();
    void ClearTemporal();
    void FadeTemporal(float from, double seconds);
    void ResetTemporalOpacity();

    // Foco: oscurece todo salvo un círculo o rectángulo de w x h centrado en `center` (coordenadas locales).
    bool ShowFocus(bool rectShape, float w, float h);
    void MoveFocus(core::Pt center);
    void HideFocus();
    bool FocusVisible() const { return focusOn_; }

    void DrawLaser(core::Box dirty, const PaintFn& paint);
    void ClearLaser();

    HWND Hwnd() const { return hwnd_; }
    int Surface() const { return surface_; }
    RECT Rect() const { return rc_; }
    int Width() const { return rc_.right - rc_.left; }
    int Height() const { return rc_.bottom - rc_.top; }
    core::Pt ToLocal(POINT screen) const { return {(float)(screen.x - rc_.left), (float)(screen.y - rc_.top)}; }

private:
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    LRESULT OnPointer(UINT m, WPARAM w);
    bool CreateFocusVisuals();

    HWND hwnd_ = nullptr;
    int surface_ = 0;
    RECT rc_{};
    Com<IDCompositionTarget> target_;
    Com<IDCompositionVisual2> root_, annot_;
    Com<IDCompositionEffectGroup> annotEffect_;
    Layer fixed_, temporal_, live_, censor_, laser_;
    // Foco: cuatro rectángulos oscuros (una superficie de 1x1 estirada) y el hueco.
    Com<IDCompositionVisual2> focusRoot_, focusRect_[4], focusHole_;
    Com<IDCompositionSurface> focusDot_, focusHoleSurf_;
    bool focusOn_ = false, focusRectShape_ = false;
    int holeW_ = 0, holeH_ = 0;
    UINT32 pointer_ = 0;  // puntero que está dibujando (0 = ninguno)
    bool rightDown_ = false;
};
