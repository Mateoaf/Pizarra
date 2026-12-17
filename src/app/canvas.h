// Lienzo de un monitor: ventana transparente encima de todo, hecha de capas de DirectComposition.
// De abajo arriba: anotaciones de la pantalla (fijas y tinta temporal), censura, espacio (pizarra o imagen
// congelada, con sus propias capas), trazo en curso, foco, láser y cuenta atrás.
// «Ocultar anotaciones» apaga solo las anotaciones: la censura sigue tapando.
// El espacio queda por encima de la censura: la pizarra opaca la tapa y la translúcida la deja tapando debajo;
// la imagen congelada lleva la censura dentro (ver SetImage).
#pragma once
#include <functional>
#include <vector>

#include "app/gfx.h"
#include "core/scene.h"
#include "core/view.h"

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

    // Espacio: Redraw, RedrawAll, DrawLive y la tinta temporal pasan a sus capas, con los trazos de la superficie
    // `match` (página o 0) y la vista `View()` (escena -> pantalla).
    bool EnterSpace(int match);
    // keepImage: quita las capas del espacio pero deja la imagen (para animar su salida); luego, DropBackdrop.
    void LeaveSpace(bool keepImage = false);
    void DropBackdrop();
    bool InSpace() const { return inSpace_; }
    void SetSpaceSurface(int match) { spaceMatch_ = match; }
    void SetView(const core::ZoomView& v) { view_ = v; }
    const core::ZoomView& View() const { return view_; }
    // Fondo de pizarra: color (ARGB) y cuadrícula (paso en píxeles; 0 = sin cuadrícula). Oculta las anotaciones
    // de la pantalla mientras está puesto.
    bool SetBoard(uint32_t background, uint32_t gridColor, float gridStep, float gridWidth);
    // Imagen congelada (BGRA de arriba abajo, w x h = el monitor). Antes de subirla se pintan opacas encima las
    // censuras: aunque la captura no las hubiera recogido, el contenido tapado no llega a la imagen.
    bool SetImage(uint32_t* px, int w, int h, const std::vector<core::Stroke>& censors);
    // Coloca la imagen según la vista; con `from` y seconds > 0, la anima desde esa vista.
    void SetImageView(const core::ZoomView& v, const core::ZoomView* from, double seconds);

    // Resaltar clics: un aro que crece y se apaga (lo anima DWM: sin temporizadores ni pintados). Coordenadas
    // locales; right: color del botón derecho.
    bool Ring(core::Pt center, bool right);
    // Halo amarillo alrededor del cursor: se pinta una vez y solo se mueve.
    bool ShowHalo(core::Pt center);
    void HideHalo();
    bool HaloVisible() const { return haloOn_; }

    // Mostrar atajos: burbuja con la combinación, que DWM apaga sola.
    void DrawKeys(core::Box dirty, const PaintFn& paint, double hold, double fade);
    void ClearKeys();

    // Cuenta atrás: capa propia encima de todo.
    void DrawClock(core::Box dirty, const PaintFn& paint);
    void ClearClock();
    void SetClockVisible(bool on);  // fuera mientras se captura la pantalla
    void BlinkClock(double seconds);  // parpadea y se apaga (DWM: sin temporizadores)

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
    bool CreatePointerVisuals();

    struct LayerSet {
        Layer fixed, temporal, censor;
    };
    LayerSet& Active() { return inSpace_ ? space_ : screen_; }
    Layer& Pick(core::LayerId id);
    RECT ScreenRect(core::Box sceneBox) const;
    void ApplyView(ID2D1DeviceContext* dc) const;
    void UpdateAnnotOpacity();
    void ClearBackdrop();

    HWND hwnd_ = nullptr;
    int surface_ = 0;
    RECT rc_{};
    Com<IDCompositionTarget> target_;
    Com<IDCompositionVisual2> root_, annot_;
    Com<IDCompositionEffectGroup> annotEffect_;
    LayerSet screen_, space_;
    Layer live_, laser_, keys_, clock_;
    bool hidden_ = false;
    // Espacio.
    Com<IDCompositionVisual2> spaceRoot_, backdrop_, spaceAnnot_;
    Com<IDCompositionEffectGroup> spaceAnnotEffect_;
    bool inSpace_ = false, boardOn_ = false;
    int spaceMatch_ = 0;
    core::ZoomView view_;
    Com<IDCompositionSurface> bgDot_, gridDot_, imageSurf_;
    // Las superficies del espacio salen de una fábrica propia: DirectComposition guarda la memoria de sus
    // superficies para reutilizarla, y soltar la fábrica al salir es lo que la devuelve (unos 13 MB del zoom).
    Com<IDCompositionSurfaceFactory> spaceFactory_;
    std::vector<Com<IDCompositionVisual2>> backdropVisuals_;
    Com<IDCompositionVisual2> imageRoot_, imageVisual_;
    Com<IDCompositionScaleTransform> imageScale_;
    Com<IDCompositionTranslateTransform> imageMove_;
    Com<IDCompositionTransform> imageTransform_;
    Layer imageCensor_;
    // Foco: cuatro rectángulos oscuros (una superficie de 1x1 estirada) y el hueco.
    Com<IDCompositionVisual2> focusRoot_, focusRect_[4], focusHole_;
    Com<IDCompositionSurface> focusDot_, focusHoleSurf_;
    bool focusOn_ = false, focusRectShape_ = false;
    int holeW_ = 0, holeH_ = 0;
    // Resaltar clics y cursor: aros reutilizados por turnos (al acabar quedan transparentes) y el halo.
    static constexpr int kRings = 6;
    Com<IDCompositionVisual2> pointerRoot_, ring_[kRings], halo_;
    Com<IDCompositionEffectGroup> ringEffect_[kRings];
    Com<IDCompositionScaleTransform> ringScale_[kRings];
    Com<IDCompositionSurface> ringSurf_[2], haloSurf_;
    int nextRing_ = 0, ringSize_ = 0, haloSize_ = 0;
    bool haloOn_ = false;
    UINT32 pointer_ = 0;  // puntero que está dibujando (0 = ninguno)
    bool rightDown_ = false;
};
