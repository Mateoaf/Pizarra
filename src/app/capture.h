// Captura de un monitor con DXGI Desktop Duplication, en la gráfica conectada a ese monitor.
// Ve lo mismo que Discord al compartir la pantalla: lo excluido de la captura no aparece.
#pragma once
#include <d3d11.h>
#include <dxgi1_2.h>

#include <cstdint>
#include <functional>
#include <vector>

#include "app/common.h"

class DesktopCapture {
public:
    // keepPixels: guarda una copia de cada imagen para Px (las pruebas); la vista del espectador no la necesita.
    bool Init(HMONITOR monitor, bool keepPixels = true);
    void Release();
    // Recoge imágenes durante `ms` milisegundos, procesando mensajes entre medias. Se queda con la última;
    // `onFrame` se llama con cada imagen nueva (para comprobar fotograma a fotograma).
    bool Grab(DWORD ms, const std::function<void()>& pump, const std::function<void()>& onFrame = {});
    // Sin esperar: si hay una imagen nueva (o es la primera), se la pasa a `use` tal cual está en la textura.
    // 1 = imagen nueva, 0 = la pantalla no ha cambiado, -1 = error (la captura ya no sirve).
    // Los cambios que caen enteros dentro de `ignore` (coordenadas del monitor) no cuentan: la vista del
    // espectador, al pintarse, provoca una imagen nueva aunque no salga en ella.
    int Poll(const std::function<void(const uint8_t* bits, size_t pitch)>& use, const RECT* ignore = nullptr);
    bool Rotated() const { return rotated_; }
    uint32_t Px(int x, int y) const {  // BGRA en un uint32 (0xAARRGGBB); 0 fuera (o si se ha perdido la captura)
        size_t i = (size_t)y * w_ + x;
        return x >= 0 && y >= 0 && x < w_ && y < h_ && i < px_.size() ? px_[i] : 0;
    }
    int Width() const { return w_; }
    int Height() const { return h_; }
    const std::wstring& AdapterName() const { return adapter_; }

private:
    HMONITOR monitor_ = nullptr;
    Com<ID3D11Device> dev_;
    Com<ID3D11DeviceContext> ctx_;
    Com<IDXGIOutputDuplication> dup_;
    Com<ID3D11Texture2D> staging_;
    std::vector<uint32_t> px_;
    int w_ = 0, h_ = 0;
    bool have_ = false, keep_ = true, rotated_ = false;
    std::wstring adapter_;
    std::vector<uint8_t> meta_;
};
