// Barra de herramientas, menú «Más», ayudas emergentes y avisos. Todo privado y sin robar el foco.
#pragma once
#include <string>
#include <vector>

#include "app/panel.h"

enum class Cmd {
    None, Grip, Mode, Pen, Highlighter, Arrow, Rect,
    Color0, Color1, Color2, Color3, Color4, Color5,
    Thinner, WidthPreview, Thicker, Temporal, Undo, Redo, Clear, More, Collapse, Expand,
    // menú «Más»
    MenuRounded, MenuHide, MenuHideBar, MenuSettings, MenuQuit,
};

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

private:
    Cmd HitTest(LPARAM l) const;
    Cmd hover_ = Cmd::None;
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
    bool RecreateAll();
    void DestroyAll();
    void RaiseAll();

    Menu menu;
    Tooltip tip;
    Toast toast;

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
