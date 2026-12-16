// Todos los textos de la interfaz, en español e inglés.
#pragma once

enum class S {
    AppName,
    ModeDraw, ModeMouse,
    ToolPen, ToolHighlighter, ToolArrow, ToolRect,
    Color, Width, WidthDown, WidthUp,
    Temporal, Undo, Redo, Clear, More, Collapse, Expand, Grip,
    MenuRounded, MenuHide, MenuHideBar, MenuSettings, MenuQuit,
    TrayShowBar, TrayHideBar, TrayAutostart,
    FirstUse,
    HotkeyBusy,
    ExcludeFailed,
    Count
};

void SetLanguage(bool spanish);
const wchar_t* Tx(S id);
