// Todos los textos de la interfaz, en español e inglés.
#pragma once

enum class S {
    AppName,
    ModeDraw, ModeMouse,
    ToolPen, ToolHighlighter, ToolArrow, ToolRect, ToolNumber, ToolFocus, ToolEllipse, ToolLine, ToolText,
    ToolEraser, ToolSelect, ToolLaser, ToolCensor,
    Color, Width, WidthDown, WidthUp,
    Temporal, Undo, Redo, Clear, More, Collapse, Expand, Grip,
    Copy, MoreTools,
    MenuFocusRect, MenuTextMono, MenuTextBackground,
    MenuRounded, MenuHide, MenuHideBar, MenuSettings, MenuQuit,
    TrayShowBar, TrayHideBar, TrayAutostart,
    FirstUse,
    HotkeyBusy,
    ExcludeFailed,
    CensorAsk, CensorRemove, CensorKeep, Copied, CopyFailed, CropHint,
    Count
};

void SetLanguage(bool spanish);
const wchar_t* Tx(S id);
