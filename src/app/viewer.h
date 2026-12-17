// Vista del espectador: ventana privada con el monitor reducido a 720p, unas diez veces por segundo.
// Lee la pantalla con Desktop Duplication (solo trabaja cuando algo cambia) y la reduce en la CPU; si no se
// puede, con GDI. Como está excluida de la captura, no se ve a sí misma.
#pragma once
#include <cstdint>

#include "app/capture.h"
#include "app/common.h"

class Viewer {
public:
    ~Viewer();
    bool Open(HMONITOR source);
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    HWND Hwnd() const { return hwnd_; }
    void NextMonitor();
    bool CaptureNow();  // también la usa el temporizador
    const uint32_t* Pixels(int* w, int* h) const;
    RECT Source() const { return src_; }
    int Frames() const { return frames_; }    // imágenes reducidas (para las pruebas)
    int Paints() const { return paints_; }
    bool UsesDuplication() const { return dupOk_; }
    // Las pruebas: un proceso solo puede duplicar cada monitor una vez, y la prueba también captura.
    bool UseDuplication(bool on);

private:
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    bool SetSource(HMONITOR m);
    void UpdateTitle();
    void Paint(HDC dc);
    void Release();

    HWND hwnd_ = nullptr;
    HDC mem_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ oldBmp_ = nullptr;
    uint32_t* bits_ = nullptr;
    int iw_ = 0, ih_ = 0, index_ = 1;
    HMONITOR mon_ = nullptr;
    DesktopCapture dup_;
    bool dupOk_ = false;
    int frames_ = 0, paints_ = 0;
    RECT src_{};
};
