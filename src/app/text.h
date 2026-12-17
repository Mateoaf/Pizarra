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
    // fase 3
    MenuZoom, MenuFreeze, MenuBoard, MenuBoardDark, MenuBoardLight, MenuBoardTranslucent, MenuBoardGrid,
    MenuClock, MenuClockStop, MenuNotes, MenuViewer, MenuSave, MenuOpen, MenuPng,
    HintZoom, HintFreeze, HintBoard, HintBoardStyle, HintGrid, HintClock, HintClockStop, HintNotes, HintViewer,
    HintSave, HintOpen, HintPng,
    BoardPage, SessionSaved, SessionSaveFailed, SessionOpened, SessionSkipped, SessionOpenFailed, PngSaved,
    PngFailed, PrivateFailed, FileSession, FilePng, NotesTitle, NotesCue, ViewerTitle, ZoomFailed, MenuBackground, MenuPointer, MenuMirror, HintMirror, MirrorTitle, MirrorPick, MirrorNoWindow, MirrorOpened, MirrorMinimized, MirrorSourceGone, MenuShow, MenuClicks, MenuHalo, MenuKeys, HintClicks, HintHalo, HintKeys,
    // ventana de ajustes (los ocho atajos, en el orden de HotkeyId)
    SetTitle, SetGeneral, SetLanguage, SetShortcuts,
    SetKeyDraw, SetKeyFocus, SetKeyHide, SetKeyClear, SetKeyZoom, SetKeyBoard, SetKeyNotes, SetKeyLaser,
    SetPress, SetBusy, SetDuplicate, SetTypes, SetInvalid, SetChanged, SetDrawing, SetColors, SetColorHint, SetReset,
    SetWidth, SetInkWait, SetInkFade, SetClock, SetOptions, SetOptClicks, SetOptHalo, SetOptKeys, SetOptFocusRect,
    SetOptMono, SetOptTextBg, SetOptRounded, SetOpenFile, SetClose,
    LiveZoomBusy, LiveZoomFailed, HintLiveZoom,
    Count
};

void SetLanguage(bool spanish);
const wchar_t* Tx(S id);
#include <string>
std::wstring Fmt(S id, const std::wstring& arg);  // sustituye %ls
