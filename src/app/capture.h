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
    bool Init(HMONITOR monitor);
    void Release();
    // Recoge imágenes durante `ms` milisegundos, procesando mensajes entre medias. Se queda con la última;
    // `onFrame` se llama con cada imagen nueva (para comprobar fotograma a fotograma).
    bool Grab(DWORD ms, const std::function<void()>& pump, const std::function<void()>& onFrame = {});
    uint32_t Px(int x, int y) const { return px_[(size_t)y * w_ + x]; }  // BGRA en un uint32 (0xAARRGGBB)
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
    bool have_ = false;
    std::wstring adapter_;
};
