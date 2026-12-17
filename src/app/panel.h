// Ventana privada (no sale en la captura) que nunca roba el foco, dibujada con Direct2D sobre
// DirectComposition. Base de la barra, el menú «Más», los avisos y las ayudas emergentes.
// Las subclases pintan en DIP: la escala del monitor se aplica sola.
#pragma once
#include "app/gfx.h"

class Panel {
public:
    virtual ~Panel() = default;
    bool Create(int x, int y, int w, int h, bool clickThrough = false);  // píxeles físicos
    void Destroy();
    bool Exists() const { return hwnd_ != nullptr; }
    void SetBounds(int x, int y, int w, int h);
    void Show(bool show);
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    void Raise();
    void Invalidate();  // repinta ahora
    bool RecreateGraphics();
    HWND Hwnd() const { return hwnd_; }
    float Scale() const { return dpi_ / 96.f; }
    RECT Bounds() const;

protected:
    virtual void Paint(ID2D1DeviceContext* dc, float w, float h) = 0;  // tamaño en DIP
    virtual LRESULT Proc(UINT m, WPARAM w, LPARAM l);
    virtual void OnDpiChanged(const RECT& suggested) { SetBounds(suggested.left, suggested.top, w_, h_); }

    HWND hwnd_ = nullptr;
    int w_ = 0, h_ = 0;
    UINT dpi_ = 96;

private:
    static LRESULT CALLBACK StaticProc(HWND h, UINT m, WPARAM w, LPARAM l);
    bool CreateSurface();
    Com<IDCompositionTarget> target_;
    Com<IDCompositionVisual2> visual_;
    Com<IDCompositionSurface> surf_;
};

// Utilidades de dibujo para los paneles.
namespace ui {
constexpr uint32_t kBg = 0xF2202124, kBgHover = 0xFF35373B, kAccent = 0xFF4C5BD4, kText = 0xFFF1F3F4,
                   kMuted = 0xFF9AA0A6, kLine = 0xFF45474C;
D2D1_COLOR_F Color(uint32_t argb);
ID2D1SolidColorBrush* Brush(ID2D1DeviceContext* dc, uint32_t argb);
IDWriteTextFormat* Font(float size, bool bold = false);
void Text(ID2D1DeviceContext* dc, const wchar_t* s, D2D1_RECT_F r, float size, uint32_t argb, bool bold = false,
          bool center = false);
float TextHeight(const wchar_t* s, float width, float size);
void ReleaseResources();
}  // namespace ui
