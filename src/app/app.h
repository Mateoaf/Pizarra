// Estado de la aplicación: modos, herramientas, monitores, atajos, bandeja y tinta temporal.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app/common.h"
#include "core/ink.h"
#include "core/scene.h"
#include "core/settings.h"

class Canvas;
bool g_deviceLostFlag();
class Bar;

enum class HotkeyId { Draw = 1, Hide, Clear, Count };
extern const uint32_t kPalette[6];

struct Options {
    bool selftest = false;
    std::wstring report;  // archivo del informe de --prueba
    bool showInCapture = false;  // --ver-en-captura: solo para capturas de desarrollo
};
extern bool g_showPanelsInCapture;

class App {
public:
    int Run(const Options& opt);

    // Estado que consulta la barra.
    bool Drawing() const { return drawSurface_ >= 0; }
    bool Hidden() const { return hidden_; }
    core::Tool Tool() const { return tool_; }
    int ColorIndex() const { return colorIndex_; }
    uint32_t Color() const { return kPalette[colorIndex_]; }
    int WidthRef() const { return widthRef_; }
    bool Temporal() const { return temporal_; }
    bool Rounded() const { return rounded_; }
    bool CanUndo() const { return scene_.CanUndo(); }
    bool CanRedo() const { return scene_.CanRedo(); }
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
    void Undo();
    void Redo();
    void ClearAll();
    void ShowBar(bool show);
    void SetBarCollapsed(bool c);
    void SaveBarPos(HWND bar);
    void OpenSettingsFile();
    void Quit();
    void ExcludeFailed();

    // Entrada desde un lienzo (coordenadas físicas relativas a su monitor).
    void PointerDown(Canvas* c, core::Pt p);
    void PointerMove(Canvas* c, const std::vector<core::Pt>& pts);
    void PointerUp(Canvas* c);
    void Wheel(int delta);
    HCURSOR Cursor();
    bool Key(UINT vk);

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
    Bar* GetBar() const { return bar_.get(); }
    HWND MainWindow() const { return hwnd_; }
    bool AddStrokeForTest(int surface, core::Stroke s);
    float WidthPxFor(int surface) const;
    void SetFadeTimes(double hold, double fade);
    bool InkActive() const;
    int CanvasCount() const;
    void CheckRecover() {
        if (g_deviceLostFlag()) RecoverDevice();
    }

private:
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
    Canvas* EnsureCanvas(Monitor& m);
    void ReleaseIdleCanvases();
    void Apply(const std::vector<core::Change>& changes);
    void AfterHistoryChange();
    void RenderLive();
    void ScheduleInk();
    void OnInkTimer();
    void RegisterHotkeys(bool warn);
    void OnHotkey(HotkeyId id);
    void PollMomentary();
    void LoadSettings();
    void SaveSettings();
    void AddTrayIcon();
    void ShowTrayMenu();
    bool Autostart() const;
    void SetAutostart(bool on);
    void UpdateCursor();
    void RaiseAll();
    void FirstUse();
    void OnSessionResume();

    HWND hwnd_ = nullptr;
    std::unique_ptr<Bar> bar_;
    std::vector<Monitor> monitors_;
    std::vector<std::wstring> surfaceNames_;  // id de superficie = posición; no se reutilizan
    core::Scene scene_;
    core::InkFade ink_;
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
    core::HotkeySpec hotkeys_[(int)HotkeyId::Count];
    bool hotkeyOk_[(int)HotkeyId::Count] = {};

    // Trazo en curso.
    bool stroking_ = false;
    bool leaveAfterStroke_ = false;
    size_t liveRendered_ = 0;  // puntos del trazo en curso ya pintados
    Canvas* strokeCanvas_ = nullptr;
    core::Stroke live_;
    core::Box liveDrawn_;   // zona ocupada por el trazo en curso en la capa
    bool renderPending_ = false;
    bool shiftAtStart_ = false;

    // Dibujo momentáneo.
    double hotkeyDownAt_ = 0;
    bool polling_ = false;
    bool enteredByHotkey_ = false;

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
