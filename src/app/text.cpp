#include "app/text.h"

static bool g_es = true;

// {español, inglés}. En los atajos, %ls se sustituye por la combinación configurada.
struct Entry {
    S id;
    const wchar_t* es;
    const wchar_t* en;
};
static constexpr Entry kText[] = {
    {S::AppName, L"Pizarra", L"Pizarra"},
    {S::ModeDraw, L"Dibujar (%ls)", L"Draw (%ls)"},
    {S::ModeMouse, L"Volver al ratón (%ls)", L"Back to mouse (%ls)"},
    {S::ToolPen, L"Lápiz (1)", L"Pen (1)"},
    {S::ToolHighlighter, L"Subrayador (2)", L"Highlighter (2)"},
    {S::ToolArrow, L"Flecha (3)", L"Arrow (3)"},
    {S::ToolRect, L"Rectángulo (4)", L"Rectangle (4)"},
    {S::ToolNumber, L"Números (5)", L"Numbers (5)"},
    {S::ToolFocus, L"Foco (6 o %ls; 6 otra vez cambia la forma)", L"Spotlight (6 or %ls; 6 again changes the shape)"},
    {S::ToolEllipse, L"Elipse (O)", L"Ellipse (O)"},
    {S::ToolLine, L"Línea (N)", L"Line (N)"},
    {S::ToolText, L"Texto (X)", L"Text (X)"},
    {S::ToolEraser, L"Borrador (E)", L"Eraser (E)"},
    {S::ToolSelect, L"Seleccionar y mover (V)", L"Select and move (V)"},
    {S::ToolLaser, L"Láser (L)", L"Laser (L)"},
    {S::ToolCensor, L"Censura (C)", L"Redact (C)"},
    {S::Color, L"Color", L"Color"},
    {S::Width, L"Grosor (rueda del ratón)", L"Width (mouse wheel)"},
    {S::WidthDown, L"Más fino", L"Thinner"},
    {S::WidthUp, L"Más grueso", L"Thicker"},
    {S::Temporal, L"Tinta temporal: se borra sola (T)", L"Temporary ink: fades by itself (T)"},
    {S::Undo, L"Deshacer (Ctrl+Z)", L"Undo (Ctrl+Z)"},
    {S::Redo, L"Rehacer (Ctrl+Y)", L"Redo (Ctrl+Y)"},
    {S::Clear, L"Borrar todo (%ls)", L"Clear all (%ls)"},
    {S::More, L"Más", L"More"},
    {S::Collapse, L"Plegar la barra", L"Collapse the bar"},
    {S::Expand, L"Pizarra: clic para abrir la barra", L"Pizarra: click to open the bar"},
    {S::Grip, L"Arrastra para mover la barra", L"Drag to move the bar"},
    {S::Copy, L"Copiar la pantalla (Ctrl+C; recorte: Ctrl+Mayús+C)", L"Copy the screen (Ctrl+C; crop: Ctrl+Shift+C)"},
    {S::MoreTools, L"Más herramientas", L"More tools"},
    {S::MenuFocusRect, L"Foco rectangular", L"Rectangular spotlight"},
    {S::MenuTextMono, L"Texto con letra monoespaciada", L"Monospaced text"},
    {S::MenuTextBackground, L"Texto con fondo", L"Text with background"},
    {S::MenuRounded, L"Rectángulos con esquinas redondeadas", L"Rounded rectangle corners"},
    {S::MenuHide, L"Ocultar anotaciones (%ls)", L"Hide annotations (%ls)"},
    {S::MenuHideBar, L"Ocultar la barra", L"Hide the bar"},
    {S::MenuSettings, L"Abrir el archivo de ajustes", L"Open the settings file"},
    {S::MenuQuit, L"Salir de Pizarra", L"Quit Pizarra"},
    {S::TrayShowBar, L"Mostrar la barra", L"Show the bar"},
    {S::TrayHideBar, L"Ocultar la barra", L"Hide the bar"},
    {S::TrayAutostart, L"Iniciar con Windows", L"Start with Windows"},
    {S::FirstUse, L"Pulsa %ls para dibujar y otra vez para volver al ratón. Mantenlo pulsado para dibujar solo mientras lo sujetas.\n"
     L"En Discord, comparte la pantalla entera o la ventana espejo.",
     L"Press %ls to draw and again to get the mouse back. Hold it to draw only while you hold it.\n"
     L"In Discord, share your entire screen or the mirror window."},
    {S::HotkeyBusy, L"Otro programa ya usa %ls. Puedes cambiarlo en el archivo de ajustes (menú de la bandeja); "
     L"mientras tanto, usa la barra.",
     L"Another program already uses %ls. You can change it in the settings file (tray menu); "
     L"meanwhile, use the bar."},
    {S::ExcludeFailed, L"Windows no ha permitido ocultar la barra de la captura: quienes miran podrían verla.",
     L"Windows did not allow hiding the bar from capture: viewers might see it."},
    {S::CensorAsk, L"Quedan %d censuras. ¿Quitarlas también?", L"%d redactions remain. Remove them too?"},
    {S::CensorRemove, L"Quitar también", L"Remove them"},
    {S::CensorKeep, L"Mantener", L"Keep"},
    {S::Copied, L"Copiado al portapapeles", L"Copied to the clipboard"},
    {S::CopyFailed, L"No se ha podido copiar", L"Could not copy"},
    {S::CropHint, L"Arrastra para elegir el recorte que se copia (Esc cancela)", L"Drag to choose the area to copy (Esc cancels)"},
};

// Cada texto en la posición de su identificador: un error de orden no compila.
static constexpr bool InOrder() {
    for (int i = 0; i < (int)(sizeof kText / sizeof kText[0]); ++i)
        if ((int)kText[i].id != i) return false;
    return (int)(sizeof kText / sizeof kText[0]) == (int)S::Count;
}
static_assert(InOrder(), "la tabla de textos no sigue el orden de S");

void SetLanguage(bool spanish) { g_es = spanish; }
const wchar_t* Tx(S id) { return g_es ? kText[(int)id].es : kText[(int)id].en; }
