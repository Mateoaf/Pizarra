// Ventana de ajustes: privada (no sale en la captura) y dibujada con Direct2D, como la barra. Cada cambio se
// aplica al momento y se guarda en ajustes.txt. Para capturar un atajo toma el teclado un momento y luego
// devuelve el foco a la ventana que lo tenía.
#pragma once
#include <string>
#include <vector>

#include "app/panel.h"

class SettingsWindow : public Panel {
public:
    enum class Kind {
        None, Close, Lang, Autostart, Hotkey, Swatch, Preset, ResetColors, WidthMinus, WidthPlus, WaitMinus, WaitPlus,
        FadeMinus, FadePlus, ClockMinus, ClockPlus, Option, OpenFile
    };
    bool Open();
    // Para las pruebas: centro de un control en píxeles de la ventana, y lo que hace pulsar una combinación.
    POINT ItemCenter(Kind k, int index) const;
    void CaptureKey(UINT vk, bool ctrl, bool alt, bool shift, bool win);
    int Capturing() const { return capturing_; }
    int EditingColor() const { return editColor_; }
    const std::wstring& Message() const { return message_; }

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;

private:
    struct Item {
        Kind kind;
        int index;
        D2D1_RECT_F r;
    };
    std::vector<Item> Layout(float* height) const;
    Item HitTest(LPARAM l) const;
    void Click(const Item& it);
    void StartCapture(int id);
    void EndCapture();

    Item hover_{Kind::None, 0, {}};
    bool tracking_ = false;
    int capturing_ = 0;  // atajo que se está capturando (HotkeyId), 0 = ninguno
    int editColor_ = 0;  // color de la paleta que se cambia al elegir uno de los propuestos
    HWND before_ = nullptr;  // ventana activa antes de capturar
    std::wstring message_;
    bool messageBad_ = false;
};
