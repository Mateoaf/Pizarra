// Lienzo de un monitor: ventana transparente encima de todo, con tres capas
// (trazos fijos, tinta temporal y trazo en curso). Solo existe mientras hay algo que mostrar.
#pragma once
#include <vector>

#include "app/gfx.h"
#include "core/scene.h"

class Canvas {
public:
    bool Create(int surface, RECT monitorRect, bool hidden);
    void Destroy();

    void SetDrawMode(bool draw);
    void SetHidden(bool hidden);
    void Raise();  // vuelve a ponerse encima de otras ventanas «siempre visibles»

    // Repinta la zona `box` de la capa fija o la temporal con los trazos de la escena.
    void Redraw(bool temporal, core::Box box, const core::Scene& scene);
    void RedrawAll(const core::Scene& scene);
    void DrawLive(const core::Stroke& s, core::Box dirty);
    void ClearLive();
    void ClearTemporal();
    void FadeTemporal(float from, double seconds);
    void ResetTemporalOpacity();

    HWND Hwnd() const { return hwnd_; }
    int Surface() const { return surface_; }
    RECT Rect() const { return rc_; }
    core::Pt ToLocal(POINT screen) const { return {(float)(screen.x - rc_.left), (float)(screen.y - rc_.top)}; }

private:
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    LRESULT OnPointer(UINT m, WPARAM w);

    HWND hwnd_ = nullptr;
    int surface_ = 0;
    RECT rc_{};
    Com<IDCompositionTarget> target_;
    Com<IDCompositionVisual2> root_;
    Layer fixed_, temporal_, live_;
    UINT32 pointer_ = 0;  // puntero que está dibujando (0 = ninguno)
};
