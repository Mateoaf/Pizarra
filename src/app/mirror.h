// Ventana espejo: enseña en vivo una ventana elegida con las anotaciones encima, para compartir en Discord solo
// esa ventana. Son dos miniaturas de DWM, una encima de otra: la de la ventana y la del lienzo de su monitor,
// recortada al marco de la ventana. No se copia ni se repinta nada, y se ve lo mismo que en la pantalla (la
// censura incluida). Una miniatura se dibuja encima de todo lo de la ventana, así que las anotaciones no pueden
// ser visuales propios del espejo: quedarían debajo.
// Es pública a propósito (no se excluye de la captura): es lo que se comparte.
#pragma once
#include <dwmapi.h>

#include "app/common.h"

class Canvas;

class Mirror {
public:
    ~Mirror();
    bool Open(HWND source);
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    HWND Hwnd() const { return hwnd_; }
    HWND Source() const { return src_; }
    int Surface() const { return surface_; }  // monitor cuyas anotaciones se ven
    // Vuelve a calcular dónde va todo (la ventana se ha movido, ha cambiado de tamaño o se ha minimizado).
    void Update();
    // El lienzo se ha rehecho (otro dispositivo gráfico u otros monitores): vuelve a enlazar su miniatura.
    void Rebind();
    // Para las pruebas: rectángulo del cliente donde se ve la ventana y escala aplicada.
    RECT Dest() const { return dest_; }
    float Scale() const { return k_; }
    bool Hooked() const { return hookMove_ || hookEnd_; }
    void SetClientSize(int w, int h);

private:
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD event, HWND h, LONG obj, LONG child, DWORD, DWORD);
    void Paint(HDC dc);
    void Unhook();

    HWND hwnd_ = nullptr, src_ = nullptr;
    HTHUMBNAIL thumb_ = nullptr, annot_ = nullptr;
    HWND annotOf_ = nullptr;  // lienzo de la miniatura de anotaciones
    HWINEVENTHOOK hookMove_ = nullptr, hookEnd_ = nullptr;
    int surface_ = -1;
    RECT dest_{};
    float k_ = 1;
    bool minimized_ = false;
};
