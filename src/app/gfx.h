// Dispositivos gráficos compartidos (D3D11 en la gráfica de bajo consumo, Direct2D, DirectComposition,
// DirectWrite) y capas de DirectComposition con superficies virtuales.
#pragma once
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_6.h>

#include "app/common.h"

struct Gfx {
    Com<ID3D11Device> d3d;
    Com<IDXGIDevice> dxgi;
    Com<ID2D1Factory1> d2f;
    Com<ID2D1Device> d2dev;
    Com<IDCompositionDesktopDevice> dcomp;
    Com<IDWriteFactory> dw;
    std::wstring adapterName;

    bool Create();
    void Release();
    bool Lost() const;  // el dispositivo se ha perdido (controlador reiniciado, suspensión...)
    void Commit();
    // Espera al siguiente fotograma del compositor (como mucho un pintado por fotograma). DwmFlush no siempre espera:
    // en Windows 11 se usa el reloj del compositor.
    void WaitFrame();
    void Trim();  // devuelve la memoria temporal del controlador (tras soltar la imagen congelada)
};
extern Gfx g_gfx;

// Si hr indica pérdida del dispositivo, lo anota para reconstruir los gráficos en el bucle principal.
bool CheckDevice(HRESULT hr, const char* what);
extern bool g_deviceLost;

// Capa: visual con una superficie virtual (solo ocupa memoria donde se ha dibujado).
class Layer {
public:
    // factory: de dónde sale la memoria (por defecto, la del dispositivo, que DirectComposition no devuelve).
    bool Create(IDCompositionVisual2* parent, int w, int h, bool withEffect, IDCompositionSurfaceFactory* factory = nullptr);
    void Release();
    void RemoveFrom(IDCompositionVisual2* parent) {
        if (visual_ && parent) parent->RemoveVisual(visual_.get());
    }
    // Empieza a pintar el rectángulo r (en coordenadas de la capa): lo limpia y recorta.
    ID2D1DeviceContext* Begin(RECT r);
    void End();
    void Trim();  // lo descarta todo
    void SetOpacity(float o);
    void AnimateOpacity(float from, double seconds);  // baja de `from` a 0
    void Blink(double seconds);                       // parpadea y se queda apagada
    void Flash(double hold, double fade);             // se ve `hold` segundos y se apaga en `fade`
    int Width() const { return w_; }
    int Height() const { return h_; }

private:
    Com<IDCompositionVisual2> visual_;
    Com<IDCompositionVirtualSurface> surf_;
    Com<IDCompositionEffectGroup> effect_;
    ID2D1DeviceContext* dc_ = nullptr;
    int w_ = 0, h_ = 0;
};
