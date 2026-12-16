#include "app/text.h"

static bool g_es = true;

// {español, inglés}. En los atajos, %ls se sustituye por la combinación configurada.
static const wchar_t* const kText[(int)S::Count][2] = {
    {L"Pizarra", L"Pizarra"},
    {L"Dibujar (%ls)", L"Draw (%ls)"},
    {L"Volver al ratón (%ls)", L"Back to mouse (%ls)"},
    {L"Lápiz (1)", L"Pen (1)"},
    {L"Subrayador (2)", L"Highlighter (2)"},
    {L"Flecha (3)", L"Arrow (3)"},
    {L"Rectángulo (4)", L"Rectangle (4)"},
    {L"Color", L"Color"},
    {L"Grosor (rueda del ratón)", L"Width (mouse wheel)"},
    {L"Más fino", L"Thinner"},
    {L"Más grueso", L"Thicker"},
    {L"Tinta temporal: se borra sola (T)", L"Temporary ink: fades by itself (T)"},
    {L"Deshacer (Ctrl+Z)", L"Undo (Ctrl+Z)"},
    {L"Rehacer (Ctrl+Y)", L"Redo (Ctrl+Y)"},
    {L"Borrar todo (%ls)", L"Clear all (%ls)"},
    {L"Más", L"More"},
    {L"Plegar la barra", L"Collapse the bar"},
    {L"Pizarra: clic para abrir la barra", L"Pizarra: click to open the bar"},
    {L"Arrastra para mover la barra", L"Drag to move the bar"},
    {L"Rectángulos con esquinas redondeadas", L"Rounded rectangle corners"},
    {L"Ocultar anotaciones (%ls)", L"Hide annotations (%ls)"},
    {L"Ocultar la barra", L"Hide the bar"},
    {L"Abrir el archivo de ajustes", L"Open the settings file"},
    {L"Salir de Pizarra", L"Quit Pizarra"},
    {L"Mostrar la barra", L"Show the bar"},
    {L"Ocultar la barra", L"Hide the bar"},
    {L"Iniciar con Windows", L"Start with Windows"},
    {L"Pulsa %ls para dibujar y otra vez para volver al ratón. Mantenlo pulsado para dibujar solo mientras lo sujetas.\n"
     L"En Discord, comparte la pantalla entera o la ventana espejo.",
     L"Press %ls to draw and again to get the mouse back. Hold it to draw only while you hold it.\n"
     L"In Discord, share your entire screen or the mirror window."},
    {L"Otro programa ya usa %ls. Puedes cambiarlo en el archivo de ajustes (menú de la bandeja); "
     L"mientras tanto, usa la barra.",
     L"Another program already uses %ls. You can change it in the settings file (tray menu); "
     L"meanwhile, use the bar."},
    {L"Windows no ha permitido ocultar la barra de la captura: quienes miran podrían verla.",
     L"Windows did not allow hiding the bar from capture: viewers might see it."},
};

void SetLanguage(bool spanish) { g_es = spanish; }
const wchar_t* Tx(S id) { return kText[(int)id][g_es ? 0 : 1]; }
