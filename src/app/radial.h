// Menú radial (clic derecho en modo dibujo): herramientas en el anillo exterior y colores en el interior.
// Se elige con un solo gesto: pulsar el botón derecho, arrastrar hasta la opción y soltar.
// Si se suelta sin moverse, se queda abierto para elegir con un clic. Es privado: no sale en la captura.
#pragma once
#include "app/panel.h"
#include "core/scene.h"

class Radial : public Panel {
public:
    void Open(POINT center, bool gesture);
    void Close();
    void HoverAt(POINT screen);
    bool ReleaseAt(POINT screen);  // fin del gesto: true si se ha elegido algo
    int Hover() const { return hover_; }
    static constexpr int kTools = 12, kColors = 6;
    static core::Tool ToolAt(int i);
    // Centro en pantalla de una opción (para las pruebas): herramientas 0..11, colores 12..17.
    POINT ItemCenter(int item) const;

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;

private:
    int HitTest(POINT screen) const;  // opción, -2 en el centro, -1 fuera
    void Pick(int item);
    int hover_ = -1;
    bool tracking_ = false;
};

// Marco del recorte que se va a copiar: privado y transparente a los clics.
class CropFrame : public Panel {
public:
    void SetRect(RECT screen);
    void Hide() { Show(false); }

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
};
