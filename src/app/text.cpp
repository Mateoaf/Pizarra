#include "app/text.h"

#include <cwchar>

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
    {S::MenuZoom, L"Zoom", L"Zoom"},
    {S::MenuFreeze, L"Congelar", L"Freeze"},
    {S::MenuBoard, L"Pizarra", L"Whiteboard"},
    {S::MenuBoardDark, L"Oscura", L"Dark"},
    {S::MenuBoardLight, L"Clara", L"Light"},
    {S::MenuBoardTranslucent, L"Translúcida", L"Translucent"},
    {S::MenuBoardGrid, L"Cuadrícula", L"Grid"},
    {S::MenuClock, L"Cuenta atrás", L"Countdown"},
    {S::MenuClockStop, L"Parar", L"Stop"},
    {S::MenuNotes, L"Notas privadas", L"Private notes"},
    {S::MenuViewer, L"Vista a 720p", L"720p view"},
    {S::MenuSave, L"Guardar sesión", L"Save session"},
    {S::MenuOpen, L"Abrir", L"Open"},
    {S::MenuPng, L"PNG", L"PNG"},
    {S::HintZoom, L"Zoom congelado (%ls). Rueda: ampliar · Ctrl+rueda: grosor · Esc: salir",
     L"Frozen zoom (%ls). Wheel: zoom · Ctrl+wheel: width · Esc: exit"},
    {S::HintFreeze, L"Congela la imagen para dibujar encima (P). Esc: soltar", L"Freeze the image to draw on it (P). Esc: release"},
    {S::HintBoard, L"Pizarra con páginas (%ls). AvPág y RePág: cambiar de página",
     L"Whiteboard with pages (%ls). PgDn and PgUp: change page"},
    {S::HintBoardStyle, L"Fondo de la pizarra", L"Whiteboard background"},
    {S::HintGrid, L"Cuadrícula en la pizarra", L"Grid on the whiteboard"},
    {S::HintClock, L"Cuenta atrás en minutos; la ve quien mira. Esc o un clic encima: parar",
     L"Countdown in minutes; viewers see it. Esc or a click on it: stop"},
    {S::HintClockStop, L"Parar la cuenta atrás", L"Stop the countdown"},
    {S::HintNotes, L"Notas que solo ves tú (%ls)", L"Notes only you can see (%ls)"},
    {S::HintViewer, L"Lo que se ve a 720p, en una ventana privada", L"What viewers see at 720p, in a private window"},
    {S::HintSave, L"Guardar las anotaciones y la pizarra (Ctrl+S)", L"Save the annotations and the whiteboard (Ctrl+S)"},
    {S::HintOpen, L"Abrir una sesión guardada (Ctrl+O)", L"Open a saved session (Ctrl+O)"},
    {S::HintPng, L"Guardar la pantalla como imagen (Ctrl+Mayús+S)", L"Save the screen as an image (Ctrl+Shift+S)"},
    {S::BoardPage, L"Pizarra · página %ls", L"Whiteboard · page %ls"},
    {S::SessionSaved, L"Sesión guardada", L"Session saved"},
    {S::SessionSaveFailed, L"No se ha podido guardar", L"Could not save"},
    {S::SessionOpened, L"Sesión abierta", L"Session opened"},
    {S::SessionSkipped, L"Sesión abierta; %ls trazos dañados no se han podido leer",
     L"Session opened; %ls damaged strokes could not be read"},
    {S::SessionOpenFailed, L"No se ha podido abrir: no es una sesión de Pizarra válida",
     L"Could not open: not a valid Pizarra session"},
    {S::PngSaved, L"Imagen guardada", L"Image saved"},
    {S::PngFailed, L"No se ha podido guardar la imagen", L"Could not save the image"},
    {S::PrivateFailed, L"Windows no ha permitido ocultar esta ventana de la captura: no se abre para que nadie la vea.",
     L"Windows did not allow hiding this window from capture: it stays closed so nobody sees it."},
    {S::FileSession, L"Sesión de Pizarra", L"Pizarra session"},
    {S::FilePng, L"Imagen PNG", L"PNG image"},
    {S::NotesTitle, L"Notas privadas: solo las ves tú", L"Private notes: only you see them"},
    {S::NotesCue, L"Escribe aquí. Esc o %ls: dejar de escribir.", L"Type here. Esc or %ls: stop typing."},
    {S::ViewerTitle, L"Vista a 720p · monitor %ls · clic: otro monitor", L"720p view · monitor %ls · click: next monitor"},
    {S::ZoomFailed, L"No se ha podido capturar la pantalla", L"Could not capture the screen"},
    {S::MenuBackground, L"Fondo", L"Background"},
    {S::MenuPointer, L"Láser sin dejar de usar el ratón (%ls)", L"Laser while still using the mouse (%ls)"},
    {S::MenuMirror, L"Espejo", L"Mirror"},
    {S::HintMirror, L"Ventana espejo: una ventana con tus anotaciones, para compartir en Discord solo esa ventana",
     L"Mirror window: one window with your annotations, to share only that window in Discord"},
    {S::MirrorTitle, L"Pizarra · espejo", L"Pizarra · mirror"},
    {S::MirrorPick, L"Haz clic en la ventana que quieres compartir. Esc: cancelar", L"Click the window you want to share. Esc: cancel"},
    {S::MirrorNoWindow, L"Ahí no hay ninguna ventana que reflejar", L"There is no window to mirror there"},
    {S::MirrorOpened, L"En Discord, comparte la ventana «Pizarra · espejo». El sonido del programa puede no transmitirse.",
     L"In Discord, share the window \"Pizarra · mirror\". The program's sound may not be transmitted."},
    {S::MirrorMinimized, L"La ventana reflejada está minimizada", L"The mirrored window is minimized"},
    {S::MirrorSourceGone, L"Se ha cerrado la ventana reflejada", L"The mirrored window was closed"},
    {S::MenuShow, L"Enseñar", L"Show"},
    {S::MenuClicks, L"Clics", L"Clicks"},
    {S::MenuHalo, L"Cursor", L"Cursor"},
    {S::MenuKeys, L"Atajos", L"Shortcuts"},
    {S::HintClicks, L"Un aro en cada clic en modo ratón: ámbar el izquierdo, azul el derecho",
     L"A ring on every click in mouse mode: amber for left, blue for right"},
    {S::HintHalo, L"Un halo amarillo alrededor del cursor en modo ratón, para que se vea dónde está",
     L"A yellow halo around the cursor in mouse mode, so viewers can see where it is"},
    {S::HintKeys, L"Enseña abajo las combinaciones con Ctrl, Alt o Win. Nunca el texto que escribes, y no guarda nada",
     L"Shows Ctrl, Alt or Win combinations at the bottom. Never the text you type, and nothing is stored"},
};

// Cada texto en la posición de su identificador: un error de orden no compila.
static constexpr bool InOrder() {
    for (int i = 0; i < (int)(sizeof kText / sizeof kText[0]); ++i)
        if ((int)kText[i].id != i) return false;
    return (int)(sizeof kText / sizeof kText[0]) == (int)S::Count;
}
static_assert(InOrder(), "la tabla de textos no sigue el orden de S");

void SetLanguage(bool spanish) { g_es = spanish; }

std::wstring Fmt(S id, const std::wstring& arg) {
    wchar_t b[1024];
    swprintf(b, 1024, Tx(id), arg.c_str());
    return b;
}
const wchar_t* Tx(S id) { return g_es ? kText[(int)id].es : kText[(int)id].en; }
