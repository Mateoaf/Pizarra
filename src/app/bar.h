// Barra de herramientas, menú «Más», ayudas emergentes y avisos. Todo privado y sin robar el foco.
#pragma once
#include <string>
#include <vector>

#include "app/panel.h"
#include "core/scene.h"

enum class Cmd {
    None, Grip, Mode, Pen, Highlighter, Arrow, Rect,
    Color0, Color1, Color2, Color3, Color4, Color5,
    Thinner, WidthPreview, Thicker, Temporal, Undo, Redo, Clear, Copy, More, Collapse, Expand,
    // menú «Más»: herramientas que no caben en la barra y opciones
    ToolExtra0, ToolExtra1, ToolExtra2, ToolExtra3, ToolExtra4, ToolExtra5, ToolExtra6, ToolExtra7, ToolExtra8,
    MenuPointer, MenuFocusRect, MenuTextMono, MenuTextBackground,
    MenuRounded, MenuHide, MenuHideBar, MenuSettings, MenuQuit,
    // filas con varios botones (fase 3)
    MenuZoom, MenuFreeze, MenuBoard, MenuBoardDark, MenuBoardLight, MenuBoardTranslucent, MenuBoardGrid,
    MenuClock1, MenuClock3, MenuClock5, MenuClock10, MenuClockCustom, MenuClockStop,
    MenuNotes, MenuViewer, MenuMirror, MenuSave, MenuOpen, MenuPng,
    MenuClicks, MenuHalo, MenuKeys,
};

// Icono de una herramienta (también lo usa el menú radial). Rectángulo en DIP.
void DrawToolIcon(ID2D1DeviceContext* dc, core::Tool t, D2D1_RECT_F r, uint32_t color);
// Herramientas que van en «Más», en orden.
extern const core::Tool kExtraTools[9];

class Tooltip : public Panel {
public:
    void ShowAt(const std::wstring& text, RECT anchor, float scale);
    void Hide() { Show(false); }

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;

private:
    std::wstring text_;
};

class Toast : public Panel {
public:
    void Notify(const std::wstring& text, RECT anchor, float scale, UINT ms);

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;

private:
    std::wstring text_;
};

class Menu : public Panel {
public:
    void Open(RECT anchor, float scale);
    void Close() { Show(false); }

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;

public:
    // Centro en pantalla de una opción (para las pruebas).
    POINT ItemCenter(Cmd c) const;

private:
    Cmd HitTest(LPARAM l) const;
    Cmd hover_ = Cmd::None;
    bool tracking_ = false;
};

// Pregunta privada tras «Borrar todo» cuando quedan censuras.
class Confirm : public Panel {
public:
    void Ask(int censors, RECT anchor, float scale);
    void Close() { Show(false); }
    // Centro en pantalla de un botón (para las pruebas): 0 = quitar, 1 = mantener.
    POINT ButtonCenter(int i) const;

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;

private:
    int HitTest(LPARAM l) const;
    D2D1_RECT_F ButtonRect(int i, float w, float h) const;
    int censors_ = 0, hover_ = -1;
    bool tracking_ = false;
};

class Bar : public Panel {
public:
    bool Init();
    void Refresh() { Invalidate(); }
    void PlaceOnMonitor(HMONITOR m);  // a la posición guardada para ese monitor
    void SetCollapsed(bool c);
    void CloseTransient();            // ayuda y menú
    void Notify(const std::wstring& text, UINT ms);
    void AskCensors(int n);
    bool RecreateAll();
    void DestroyAll();
    void RaiseAll();

    Menu menu;
    Tooltip tip;
    Toast toast;
    Confirm confirm;

protected:
    void Paint(ID2D1DeviceContext* dc, float w, float h) override;
    LRESULT Proc(UINT m, WPARAM w, LPARAM l) override;
    void OnDpiChanged(const RECT& suggested) override;

private:
    struct Item {
        Cmd cmd;
        D2D1_RECT_F r;
    };
    void Layout();
    SIZE SizePx() const;
    Cmd HitTest(LPARAM l) const;
    D2D1_RECT_F ItemRect(Cmd c) const;
    std::wstring TooltipFor(Cmd c) const;
    void Execute(Cmd c);
    void ClampToMonitor();

    std::vector<Item> items_;
    float widthDip_ = 0, heightDip_ = 0;
    Cmd hover_ = Cmd::None, pressed_ = Cmd::None;
    bool tracking_ = false, dragging_ = false, moved_ = false;
    POINT dragStart_{}, winStart_{};
};
