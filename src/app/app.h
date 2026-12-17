// Estado de la aplicación: modos, herramientas, monitores, atajos, bandeja y tinta temporal.
// app.cpp: arranque, ajustes, atajos, monitores, modos y bandeja. tools.cpp: entrada y herramientas.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app/common.h"
#include "app/render.h"
#include "core/ink.h"
#include "core/scene.h"
#include "core/settings.h"
#include "core/shapes.h"
#include "core/textedit.h"
#include "core/view.h"

class Canvas;
class Bar;
class Radial;
class CropFrame;
class Notes;
class Viewer;
class Mirror;
bool g_deviceLostFlag();

enum class HotkeyId { Draw = 1, Focus, Hide, Clear, Zoom, Board, Notes, Laser, Count };
// Resultado de cambiar un atajo desde la ventana de ajustes.
enum class HotkeyChange { Ok, Invalid, Types, Duplicate, Busy };
// Colores que se ofrecen al cambiar uno de la paleta.
extern const uint32_t kPresetColors[18];
// Dónde se dibuja: la pantalla, la pizarra o la imagen congelada (zoom o congelar). Cada uno con su historial.
enum class Space { Screen, Board, Frozen };
enum class BoardStyle { Dark, Light, Translucent };
extern const uint32_t kPalette[6];

struct Options {
    bool selftest = false;
    std::wstring report;         // archivo del informe de --prueba
    bool showInCapture = false;  // --ver-en-captura: solo para capturas de desarrollo
};
extern bool g_showPanelsInCapture;

class App {
public:
    int Run(const Options& opt);

    // Estado que consultan la barra y el menú radial.
    bool Drawing() const { return drawSurface_ >= 0; }
    bool Hidden() const { return hidden_; }
    core::Tool Tool() const { return tool_; }
    int ColorIndex() const { return colorIndex_; }
    uint32_t Color() const { return palette_[colorIndex_]; }
    const uint32_t* Palette() const { return palette_; }
    int WidthRef() const { return widthRef_; }
    bool Temporal() const { return temporal_; }
    bool Rounded() const { return rounded_; }
    bool FocusOn() const { return focusOn_; }
    bool ClickRings() const { return clicksOn_; }
    bool Halo() const { return haloOn_; }
    void SetClickRings(bool on);
    void SetHalo(bool on);
    int HaloSurface() const { return haloSurface_; }
    void ClickRingForTest(bool right) { ClickRing(right); }
    // Ventana de ajustes (y lo que cambia desde ella, aplicado al momento y guardado en ajustes.txt).
    void OpenSettings();
    void SettingsClosed();
    bool SettingsVisible() const;
    class SettingsWindow* GetSettingsWindow() const { return settingsWin_.get(); }
    bool Spanish() const { return lang_ == "es"; }
    std::string SettingValue(const std::string& key) const { return settings_.Get(key); }
    void SetSpanish(bool es);
    void SetPaletteColor(int i, uint32_t argb);
    void ResetPalette();
    double InkWait() const { return ink_.HoldSeconds(); }
    double InkFadeTime() const { return ink_.FadeSeconds(); }
    void SetInkTimes(double wait, double fade);
    void SetCountdownMinutes(int m);
    const core::HotkeySpec& Hotkey(HotkeyId id) const { return hotkeys_[(int)id]; }
    bool HotkeyOk(HotkeyId id) const { return hotkeyOk_[(int)id]; }
    // Comprueba y registra un atajo nuevo; si no se puede, deja el anterior. other: con qué choca.
    HotkeyChange SetHotkey(HotkeyId id, const core::HotkeySpec& h, std::wstring* other);
    void SuspendHotkeys(bool on);  // mientras se captura una combinación, los atajos no saltan
    bool Autostart() const;
    void SetAutostart(bool on);
    bool ShowKeys() const { return keysOn_; }
    void SetShowKeys(bool on);
    bool RawKeyboardActive() const { return rawKeyboard_; }
    int KeysSurface() const { return keysSurface_; }
    bool PointerOn() const { return pointerOn_; }  // láser en modo ratón (Ctrl+Alt+L)
    bool FocusRect() const { return focusRect_; }
    bool TextMono() const { return textMono_; }
    bool TextBackground() const { return textBackground_; }
    bool CanUndo() const { return Sc().CanUndo(); }
    bool CanRedo() const { return Sc().CanRedo(); }
    Space CurrentSpace() const { return space_; }
    bool Zooming() const { return space_ == Space::Frozen && zoomMode_; }
    bool FrozenStill() const { return space_ == Space::Frozen && !zoomMode_; }
    bool OnBoard() const { return space_ == Space::Board; }
    int Page() const { return page_; }
    int Pages() const { return pages_; }
    BoardStyle GetBoardStyle() const { return boardStyle_; }
    bool BoardGrid() const { return boardGrid_; }
    bool CountdownOn() const { return clockSurface_ >= 0; }
    bool NotesVisible() const;
    bool ViewerVisible() const;
    bool BarCollapsed() const { return barCollapsed_; }
    std::wstring HotkeyText(HotkeyId id) const;
    bool BarPosFor(const wchar_t* device, POINT* p) const;

    // Acciones.
    void ToggleDraw();
    void EnterDraw(HMONITOR m);
    void LeaveDraw();
    void SetTool(core::Tool t, bool fromUi);
    void SetColor(int i, bool fromUi);
    void SetWidth(int ref);
    void SetTemporal(bool on);
    void SetRounded(bool on);
    void SetHidden(bool on);
    void SetFocus(bool on);
    void SetPointer(bool on);
    void SetFocusRect(bool rect);
    void SetTextMono(bool on);
    void SetTextBackground(bool on);
    void Undo();
    void Redo();
    void ClearAll();
    void ConfirmClearCensors(bool remove);
    void CopyScreen(bool crop);
    // present.cpp: zoom, congelar, pizarra, cuenta atrás, notas, vista del espectador y sesiones.
    void ToggleZoom();       // zoom en vivo; desde «congelar», el zoom sobre esa imagen
    void ToggleFrozenZoom();  // zoom sobre una imagen congelada
    bool LiveZooming() const { return lz_.on; }
    const core::ZoomView& LiveView() const { return lz_.view; }
    bool LiveAnimating() const { return lz_.animating; }
    void ToggleFreeze();
    void ToggleBoard();
    void LeaveSpace();
    void NextPage();
    void PrevPage();
    void SetBoardStyle(BoardStyle s);
    void SetBoardGrid(bool on);
    void StartCountdown(int seconds);
    void StopCountdown();
    void ToggleNotes();
    void ToggleViewer();
    // Ventana espejo: un clic elige la ventana (o la cierra si ya está abierta).
    void ToggleMirror();
    bool OpenMirror(HWND source);
    void MirrorClosed();
    void MirrorSourceClosed();
    void MirrorSurfaceChanged() { ReleaseIdleCanvases(); }
    bool MirrorVisible() const;
    bool MirrorPicking() const { return mirrorPick_; }
    Mirror* GetMirror() const { return mirror_.get(); }
    Canvas* CanvasOn(HMONITOR h, int* surface);
    void SaveSession();
    void OpenSession();
    void SavePng();
    int CountdownMinutes() const { return countdownCustom_; }
    void NotesClosed();
    void ViewerClosed();
    bool NotesRect(RECT* r) const;
    // Las pruebas usan otro archivo: nunca tocan las notas del usuario.
    std::wstring NotesPath() const { return notesPath_.empty() ? AppDataDir() + L"\\notas.txt" : notesPath_; }
    void SetNotesPathForTest(const std::wstring& p) { notesPath_ = p; }
    void SetNotesRect(const RECT& r);
    void ShowBar(bool show);
    void SetBarCollapsed(bool c);
    void SaveBarPos(HWND bar);
    void OpenSettingsFile();
    void Quit();
    void ExcludeFailed();

    // Entrada desde un lienzo (coordenadas físicas relativas a su monitor).
    // pressure: lápiz digital, 0..1 (una por punto); sin presión, -1 o nullptr.
    void PointerDown(Canvas* c, core::Pt p, float pressure = -1);
    void PointerMove(Canvas* c, const std::vector<core::Pt>& pts, const std::vector<float>* pressure = nullptr);
    void PointerUp(Canvas* c);
    void PointerHover(Canvas* c, core::Pt p);
    void PointerLeave(Canvas* c);
    void RightDown(Canvas* c, POINT screen);
    void RightMove(POINT screen);
    void RightUp(POINT screen);
    void RightCancel();
    void Wheel(int delta);
    HCURSOR Cursor();
    bool Key(UINT vk);
    bool Char(wchar_t ch);

    // Para las pruebas de integración.
    struct Monitor {
        int surface;
        std::wstring device;
        HMONITOR handle;
        RECT rect;
        std::unique_ptr<Canvas> canvas;
    };
    const std::vector<Monitor>& Monitors() const { return monitors_; }
    const core::Scene& Scene() const { return scene_; }
    const core::Scene& BoardScene() const { return board_; }
    const core::Scene& FrozenScene() const { return frozen_; }
    const core::ZoomView& View() const { return view_; }
    bool ViewAnimating() const { return viewAnimating_; }
    bool SaveSessionTo(const std::wstring& path);
    bool OpenSessionFrom(const std::wstring& path, int* skipped = nullptr);
    bool SavePngTo(const std::wstring& path);
    Notes* GetNotes() const { return notes_.get(); }
    Viewer* GetViewer() const { return viewer_.get(); }
    int CountdownShown() const { return clockShown_; }
    Bar* GetBar() const { return bar_.get(); }
    Radial* GetRadial() const { return radial_.get(); }
    HWND MainWindow() const { return hwnd_; }
    uint32_t AddStrokeForTest(int surface, core::Stroke s);
    bool SelectForTest(std::vector<uint32_t> ids, int surface);
    bool MoveSelectionForTest(core::Pt d);
    void OpenRadialForTest(POINT screen);
    float WidthPxFor(int surface) const;
    void SetFadeTimes(double hold, double fade);
    bool InkActive() const;
    int CanvasCount() const;
    bool RawInputActive() const { return rawInput_; }
    bool CensorPromptVisible() const;
    void CheckRecover() {
        if (g_deviceLostFlag()) RecoverDevice();
    }

private:
    friend class Radial;
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e);
    int Loop();
    void ApplySettings(bool warnHotkeys);
    void ReloadSettingsIfChanged();
    LRESULT HandleMessage(UINT m, WPARAM w, LPARAM l);
    bool InitGraphics();
    void RecoverDevice();
    void RefreshMonitors();
    Monitor* MonitorFor(int surface);
    Monitor* MonitorAt(POINT p);
    Canvas* CanvasFor(int surface);
    Canvas* EnsureCanvas(Monitor& m);
    void ReleaseIdleCanvases();
    void Apply(const std::vector<core::Change>& changes);
    void AfterHistoryChange();
    void RegisterHotkeys(bool warn);
    void OnHotkey(HotkeyId id);
    void PollMomentary();
    void LoadSettings();
    void SaveSettings();
    void AddTrayIcon();
    void ShowTrayMenu();
    void RaiseAll();
    // Mientras hay lienzo, se vigila que ninguna ventana «siempre encima» de otro programa se le ponga delante: si
    // no, taparía la censura (DECISIONES.md, fase 0). Sin lienzo no hay ganchos.
    void SyncZOrderHook();
    void KeepOnTop();
    static void CALLBACK OnZOrderEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD);
    HWINEVENTHOOK zHooks_[3] = {};
    bool zPending_ = false;
    void FirstUse();
    void Notify(const std::wstring& text, UINT ms);

    // tools.cpp
    void ScheduleInk();
    void OnInkTimer();
    void PauseInk();   // empieza algo temporal: el reloj de la tinta se para
    void ResumeInk();  // terminado: vuelve a contar
    void StartStroke(Canvas* c, core::Pt p, float pressure = -1);
    void FinishStroke(Canvas* c);
    void RenderLive();
    void RenderOverlay();          // selección, recuadro o texto en edición
    core::Box SelectionBox() const;
    void ClearSelection();
    void DeleteSelection();
    void DuplicateSelection();
    void RecolorSelection();
    int HandleAt(core::Pt p) const;  // tirador de la selección bajo el punto (-1 si ninguno)
    void EraseAt(Canvas* c, core::Pt a, core::Pt b);
    void StartText(Canvas* c, core::Pt p, uint32_t existing);
    void FinishText();
    void RenderLaser();
    void ClearLaserTrail();
    void FollowFocus();
    void UpdateFocusShape();
    void SetRawInput(bool on);
    void UpdateRawInput() { SetRawInput(focusOn_ || pointerOn_ || clicksOn_ || haloOn_); }
    void OnRawInput(HRAWINPUT h);
    void OnRawKey(const RAWKEYBOARD& k);
    void SetRawKeyboard(bool on);
    void ShowShortcut(const std::wstring& text);
    void ClickRing(bool right);
    void FollowHalo();
    void AddLaserPoint(Canvas* c, core::Pt p);
    void FollowPointer();
    void OnSmartTimer();
    void UpdateCursor();
    bool CaptureToClipboard(HMONITOR mon, RECT screenRect);
    void RenderClipboardDib();
    void ClipboardMessage(UINT m);
    float FocusDiameterPx(int surface) const;
    float FontPxFor(int surface) const;
    // El espacio activo y su relación con el monitor.
    core::Scene& Sc() { return space_ == Space::Board ? board_ : space_ == Space::Frozen ? frozen_ : scene_; }
    const core::Scene& Sc() const { return space_ == Space::Board ? board_ : space_ == Space::Frozen ? frozen_ : scene_; }
    int SceneSurface(Canvas* c) const;     // superficie de los trazos que se dibujan en ese lienzo
    Canvas* SceneCanvas(int sceneSurface); // lienzo donde se ve una superficie del espacio activo
    float SceneScale(Canvas* c) const;     // píxeles de escena por píxel de pantalla (1 / ampliación)
    core::Pt ToScene(Canvas* c, core::Pt screen) const;
    // present.cpp
    // fromLive: congela el zoom en vivo con su misma vista (la imagen se toma antes de quitar la lupa).
    bool EnterSpace(Space s, bool zoom, bool fromLive = false);
    void ExitSpace(bool animate);
    void DropTemporalInk();            // la tinta temporal del espacio activo se va ya
    void TrimGraphics();
    void OnAnimTimer();
    // Zoom en vivo (livezoom.cpp).
    bool StartLiveZoom();
    void StopLiveZoom(bool animate, bool leaveDraw = true);
    void AnimateLive(double seconds);
    void OnLiveTimer();
    void LiveFollow(Canvas* c, core::Pt p);
    void LiveWheel(int delta);
    void SetLiveZoom(float zoom);
    void ApplyLive();
    struct LiveZoom {
        bool on = false, leavesDraw = false, closing = false, animating = false;
        int surface = -1;
        core::ZoomView view;
        float fromZoom = 1, toZoom = 1;
        double animStart = 0, animSeconds = 0;
    } lz_;
    void FollowHistoryPage(const std::vector<core::Change>& ch);
    bool ClockHit(Canvas* c, core::Pt screen) const;
    HWND DialogOwner();
    void ApplyBoardBackground(Canvas* c);
    void ShowPage(int page);
    void UpdateView(core::Pt cursor);
    void OnViewTimer();
    void RenderSpace();
    void FollowZoom(Canvas* c, core::Pt screen);
    void ZoomWheel(int delta);
    void RenderClock();
    void OnClockTimer();
    bool CaptureMonitor(const RECT& r, std::vector<uint32_t>* px);
    void PrepareCapture(bool start);

    HWND hwnd_ = nullptr;
    std::unique_ptr<Bar> bar_;
    std::unique_ptr<Radial> radial_;
    std::unique_ptr<CropFrame> cropFrame_;
    std::vector<Monitor> monitors_;
    std::vector<std::wstring> surfaceNames_;  // id de superficie = posición; no se reutilizan
    core::Scene scene_, board_, frozen_;
    core::InkFade ink_;
    // Espacio activo.
    Space space_ = Space::Screen;
    int spaceSurface_ = -1;         // monitor donde se ve
    bool spaceLeavesDraw_ = false;  // abrirlo entró en modo dibujo: cerrarlo vuelve al ratón
    bool zoomMode_ = false;
    core::ZoomView view_;
    // Vista con la que la imagen congelada queda en su sitio real (a ella vuelve la salida animada). Es 1x, salvo al
    // congelar el zoom en vivo: entonces la imagen es la pantalla ya ampliada y su sitio es la zona que se veía.
    core::ZoomView frozenHome_;
    core::Pt viewCursor_;
    bool viewAnimating_ = false, viewDirty_ = false;
    int dropSurface_ = -1;          // lienzo que aún enseña la salida animada del zoom
    HMONITOR pngMonitor_ = nullptr;
    double viewAt_ = 0;
    // Pizarra.
    int page_ = 0, pages_ = 1;
    int boardW_ = 0, boardH_ = 0;   // monitor donde se dibujaron sus trazos
    BoardStyle boardStyle_ = BoardStyle::Dark;
    bool boardGrid_ = false;
    // Cuenta atrás.
    int clockSurface_ = -1, clockShown_ = -1, countdownCustom_ = 15;
    double clockEnd_ = 0;
    bool clockDone_ = false;
    core::Box clockDrawn_;
    std::unique_ptr<Notes> notes_;
    std::wstring notesPath_;
    std::unique_ptr<Viewer> viewer_;
    std::unique_ptr<Mirror> mirror_;
    std::unique_ptr<class SettingsWindow> settingsWin_;
    uint32_t palette_[6] = {};
    bool testAutostart_ = false;  // en la prueba no se toca el registro
    bool mirrorPick_ = false, pickLeavesDraw_ = false;
    HWND WindowAt(POINT p) const;
    void EndMirrorPick();
    core::Settings settings_;
    std::wstring settingsPath_;
    std::string lastSettingsText_;
    std::string lang_ = "es";

    int drawSurface_ = -1;  // monitor en modo dibujo; -1 = modo ratón
    HWND prevForeground_ = nullptr;
    bool hidden_ = false;
    core::Tool tool_ = core::Tool::Pen;
    int colorIndex_ = 0;
    int widthRef_ = 4;
    bool temporal_ = false, rounded_ = true, barCollapsed_ = false, barVisible_ = true;
    bool textMono_ = false, textBackground_ = false;
    core::HotkeySpec hotkeys_[(int)HotkeyId::Count];
    bool hotkeyOk_[(int)HotkeyId::Count] = {};
    bool hotkeysSuspended_ = false;

    // Arrastre en curso sobre el lienzo.
    enum class Drag { None, Stroke, Move, Resize, Band, Erase, Crop };
    Drag drag_ = Drag::None;
    Canvas* dragCanvas_ = nullptr;
    core::Pt dragStart_, dragLast_;
    bool leaveAfterStroke_ = false;
    core::Stroke live_;
    size_t liveRendered_ = 0;     // puntos del trazo en curso ya pintados
    core::Box liveDrawn_;         // zona ocupada en la capa del trazo en curso
    bool renderPending_ = false;
    // Forma inteligente.
    bool smartDone_ = false;
    std::vector<core::Pt> smartOrig_;
    std::vector<float> smartOrigPressure_;
    core::Pt smartAnchor_;
    // Selección.
    std::vector<uint32_t> selected_;
    int selSurface_ = -1;
    std::vector<core::Stroke> before_;  // estado de la selección al empezar a moverla
    core::Box selStartBox_, band_;
    int handle_ = -1;
    int erased_ = 0;              // acciones del borrador en este arrastre
    // Texto.
    bool editing_ = false;
    core::TextEdit edit_;
    core::Stroke text_;
    Canvas* textCanvas_ = nullptr;
    int textMerge_ = 0;           // 1 si se edita un texto que ya existía
    // Recorte para copiar y última copia (el PNG; el mapa de bits se hace si alguien lo pide).
    bool cropArmed_ = false;
    std::vector<uint8_t> clipPng_;
    int clipW_ = 0, clipH_ = 0;
    // Láser.
    std::vector<LaserPoint> laser_;
    Canvas* laserCanvas_ = nullptr;
    core::Box laserDrawn_;
    bool laserPending_ = false, pointerOn_ = false;
    POINT pointerAt_{LONG_MIN, LONG_MIN};
    double laserAt_ = 0, focusAt_ = 0;  // último pintado
    // Foco.
    bool focusOn_ = false, focusRect_ = false, focusPending_ = false, rawInput_ = false;
    // Resaltar clics (aros) y cursor (halo), para los que miran. Monitor del último aro y del halo (-1: ninguno).
    bool clicksOn_ = false, haloOn_ = false, haloPending_ = false;
    int ringSurface_ = -1, haloSurface_ = -1;
    // Mostrar atajos: solo la tecla de la última combinación enseñada (para no repetirla al mantenerla pulsada),
    // el monitor de la burbuja y dónde está pintada. No se guarda ninguna pulsación.
    bool keysOn_ = false, rawKeyboard_ = false;
    int keysHeldVk_ = 0, keysSurface_ = -1;
    unsigned keyMods_ = 0;  // modificadores pulsados, según la propia entrada (Ctrl, Alt, Mayús y Win, izquierdo y derecho)
    core::Box keysDrawn_{};
    int focusSizeRef_ = 240;      // diámetro a 720p
    int focusSurface_ = -1;
    // Menú radial.
    bool radialGesture_ = false;
    POINT radialOrigin_{};

    // Dibujo momentáneo.
    double hotkeyDownAt_ = 0;
    bool polling_ = false;

    bool fading_ = false;
    HCURSOR cursor_ = nullptr;
    int cursorKey_ = -1;
    UINT taskbarCreated_ = 0;
    bool selftest_ = false;
    bool excludeWarned_ = false;
};
extern App g_app;

constexpr UINT WM_APP_RENDER = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT WM_APP_SHOWBAR = WM_APP + 3;  // otra instancia pide mostrarse
constexpr UINT WM_APP_WARN = WM_APP + 4;
constexpr UINT WM_APP_LASER = WM_APP + 5;
constexpr UINT WM_APP_FOCUS = WM_APP + 6;
constexpr UINT WM_APP_HALO = WM_APP + 20;
constexpr UINT WM_APP_ZORDER = WM_APP + 21;  // otra ventana «siempre encima» puede haber subido por encima del lienzo
constexpr UINT WM_APP_VIEW = WM_APP + 7;
constexpr UINT WM_APP_CLOSED = WM_APP + 8;  // wParam 1: notas, 2: vista del espectador, 3: espejo

// PNG de 32 bits a partir de píxeles BGRA de arriba abajo (tools.cpp).
bool EncodePng(const uint32_t* px, int w, int h, std::vector<uint8_t>* out);

constexpr UINT_PTR kTimerInk = 10, kTimerPoll = 11, kTimerDisplay = 12, kTimerRecover = 13, kTimerSmart = 14,
                    kTimerLaser = 15, kTimerFocus = 16, kTimerView = 17, kTimerClock = 18, kTimerViewer = 19,
                    kTimerNotes = 20, kTimerAnim = 21, kTimerLive = 22;
constexpr double kZoomInSeconds = 0.2, kZoomOutSeconds = 0.16;
// La lupa de Windows (livezoom.cpp): vuelve a 1x desde cualquier sitio, también si la app falla.
void ResetMagnifierNow();
bool MagnifierTransform(float* zoom, int* x, int* y);
// Ritmo de pintado del láser y del foco: un fotograma cada ~16 ms, solo mientras se mueven.
constexpr double kFrameSeconds = 0.015;
