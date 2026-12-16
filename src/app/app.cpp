#include "app/app.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/bar.h"
#include "app/canvas.h"
#include "app/gfx.h"
#include "app/icons.h"
#include "app/render.h"
#include "app/selftest.h"
#include "app/text.h"

using core::Box;
using core::Pt;

App g_app;
bool g_deviceLostFlag() { return g_deviceLost; }

// Amarillo, cian, verde, naranja, blanco y negro. Sin rojo fino: se emborrona al comprimir.
const uint32_t kPalette[6] = {0xFFFFD60A, 0xFF00D8FF, 0xFF3DDC5A, 0xFFFF8A00, 0xFFFFFFFF, 0xFF111111};

namespace {

constexpr UINT_PTR kTimerInk = 10, kTimerPoll = 11, kTimerDisplay = 12, kTimerRecover = 13;
constexpr UINT WM_APP_WARN = WM_APP + 4;
constexpr UINT kTrayId = 1;
constexpr double kTapSeconds = 0.35;  // pulsación más corta: alterna; más larga: dibujo momentáneo
const wchar_t kMainClass[] = L"PizarraPrincipal";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

const char* const kHotkeyKey[] = {"", "atajo_dibujar", "atajo_ocultar", "atajo_borrar"};
const char* const kHotkeyDefault[] = {"", "Ctrl+Alt+D", "Ctrl+Alt+H", "Ctrl+Alt+B"};

UINT VirtualKey(const std::string& key) {
    if (key.size() == 1) return (UINT)(unsigned char)key[0];  // letra o dígito, en mayúsculas
    if (key.size() >= 2 && key[0] == 'F') return VK_F1 + std::atoi(key.c_str() + 1) - 1;
    return 0;
}

std::wstring Fmt(S id, const std::wstring& arg) {
    wchar_t b[1024];
    swprintf(b, 1024, Tx(id), arg.c_str());
    return b;
}

bool ReduceAnimations() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return !on;
}

bool IsOurWindow(HWND h) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return pid == GetCurrentProcessId();
}

}  // namespace

// ---------------------------------------------------------------- arranque

bool g_showPanelsInCapture = false;

int App::Run(const Options& opt) {
    selftest_ = opt.selftest;
    g_showPanelsInCapture = opt.showInCapture && !opt.selftest;
    HANDLE mutex = nullptr;
    if (!selftest_) {
        mutex = CreateMutexW(nullptr, TRUE, L"Local\\PizarraUnaSolaInstancia");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            if (HWND other = FindWindowW(kMainClass, nullptr)) PostMessageW(other, WM_APP_SHOWBAR, 0, 0);
            return 0;
        }
    }
    SetUnhandledExceptionFilter(CrashFilter);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    LogOpen();
    Log("Pizarra arranca%s", selftest_ ? " en modo prueba" : "");
    EnableMouseInPointer(TRUE);

    if (!selftest_) settingsPath_ = AppDataDir() + L"\\ajustes.txt";  // la prueba no toca los ajustes del usuario
    LoadSettings();

    WNDCLASSW wc{};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kMainClass;
    RegisterClassW(&wc);
    // Ventana invisible (no «solo mensajes») para recibir la bandeja y los avisos de cambios de pantalla.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kMainClass, L"Pizarra", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            GetModuleHandleW(nullptr), nullptr);
    if (!hwnd_) return 1;
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

    if (!InitGraphics()) {
        MessageBoxW(nullptr, L"No se ha podido iniciar Direct3D / Direct2D.", L"Pizarra", MB_ICONERROR);
        return 1;
    }
    RefreshMonitors();
    if (!selftest_) {
        AddTrayIcon();
        RegisterHotkeys(true);
        FirstUse();
    }
    int code = selftest_ ? RunSelfTest(opt.report) : Loop();

    if (Drawing()) LeaveDraw();
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->Destroy();
    monitors_.clear();
    if (bar_) bar_->DestroyAll();
    bar_.reset();
    if (!selftest_) {
        NOTIFYICONDATAW nid{sizeof nid};
        nid.hWnd = hwnd_;
        nid.uID = kTrayId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
    }
    if (hwnd_) DestroyWindow(hwnd_);
    ReleaseRenderResources();
    ui::ReleaseResources();
    g_gfx.Release();
    if (mutex) CloseHandle(mutex);
    Log("Pizarra termina");
    return code;
}

int App::Loop() {
    // Espera mensajes o cambios en la carpeta de ajustes, sin temporizadores.
    HANDLE change = FindFirstChangeNotificationW(AppDataDir().c_str(), FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE);
    MSG msg;
    for (;;) {
        DWORD n = change != INVALID_HANDLE_VALUE ? 1 : 0;
        DWORD r = MsgWaitForMultipleObjectsEx(n, n ? &change : nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (n && r == WAIT_OBJECT_0) {
            FindNextChangeNotification(change);
            ReloadSettingsIfChanged();
        }
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                if (change != INVALID_HANDLE_VALUE) FindCloseChangeNotification(change);
                return (int)msg.wParam;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (g_deviceLost) RecoverDevice();
        }
    }
}

bool App::InitGraphics() {
    if (!g_gfx.Create()) return false;
    bar_ = std::make_unique<Bar>();
    if (!bar_->Init()) return false;
    if (barVisible_ || selftest_) bar_->Show(true);
    g_gfx.Commit();
    return true;
}

void App::RecoverDevice() {
    g_deviceLost = false;
    Log("Dispositivo gráfico perdido: se reconstruye");
    bool wasDrawing = Drawing();
    HMONITOR drawMon = wasDrawing && MonitorFor(drawSurface_) ? MonitorFor(drawSurface_)->handle : nullptr;
    if (stroking_) {
        stroking_ = false;
        strokeCanvas_ = nullptr;
    }
    drawSurface_ = -1;
    for (Monitor& m : monitors_) {
        if (m.canvas) m.canvas->Destroy();
        m.canvas.reset();
    }
    if (bar_) bar_->DestroyAll();
    bar_.reset();
    ReleaseRenderResources();
    ui::ReleaseResources();
    g_gfx.Release();
    if (!InitGraphics()) {
        Log("No se han podido recrear los gráficos; se reintenta en 1 s");
        g_gfx.Release();
        bar_.reset();
        StartTimer(hwnd_, kTimerRecover, 1000);
        return;
    }
    for (Monitor& m : monitors_)
        if (scene_.HasStrokes(m.surface)) EnsureCanvas(m);
    if (wasDrawing && drawMon) EnterDraw(drawMon);
    g_gfx.Commit();
}

LONG WINAPI App::CrashFilter(EXCEPTION_POINTERS* e) {
    // Si algo falla, el lienzo no puede quedarse tapando la pantalla ni bloqueando clics.
    for (Monitor& m : g_app.monitors_)
        if (m.canvas && m.canvas->Hwnd()) ShowWindow(m.canvas->Hwnd(), SW_HIDE);
    Log("FALLO 0x%08lX", e && e->ExceptionRecord ? e->ExceptionRecord->ExceptionCode : 0);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}

// ---------------------------------------------------------------- ajustes

void App::LoadSettings() {
    std::string text;
    if (!settingsPath_.empty() && ReadFileUtf8(settingsPath_, &text)) {
        settings_ = core::Settings();
        settings_.Parse(text);
        lastSettingsText_ = text;
    }
    std::string lang = settings_.Get("idioma");
    if (lang.empty()) lang = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_SPANISH ? "es" : "en";
    lang_ = lang == "en" ? "en" : "es";
    SetLanguage(lang_ == "es");
    colorIndex_ = std::clamp(settings_.GetInt("color", 0), 0, 5);
    widthRef_ = std::clamp(settings_.GetInt("grosor", 4), 2, 16);
    tool_ = (core::Tool)std::clamp(settings_.GetInt("herramienta", 0), 0, (int)core::Tool::Count - 1);
    temporal_ = settings_.GetBool("tinta_temporal", false);
    rounded_ = settings_.GetBool("esquinas_redondeadas", true);
    barCollapsed_ = settings_.GetBool("barra_plegada", false);
    barVisible_ = settings_.GetBool("barra_visible", true);
    ink_.Configure(std::clamp(settings_.GetDouble("tinta_segundos", 2.5), 0.3, 60.0),
                   std::clamp(settings_.GetDouble("tinta_fundido", 0.6), 0.0, 5.0));
    for (int i = 1; i < (int)HotkeyId::Count; ++i) {
        core::HotkeySpec h;
        if (!core::ParseHotkey(settings_.Get(kHotkeyKey[i], kHotkeyDefault[i]), &h)) {
            Log("Atajo no válido en %s; se usa el de serie", kHotkeyKey[i]);
            core::ParseHotkey(kHotkeyDefault[i], &h);
        }
        hotkeys_[i] = h;
    }
}

void App::SaveSettings() {
    if (settingsPath_.empty()) return;
    settings_.SetInt("color", colorIndex_);
    settings_.SetInt("grosor", widthRef_);
    settings_.SetInt("herramienta", (int)tool_);
    settings_.SetBool("tinta_temporal", temporal_);
    settings_.SetBool("esquinas_redondeadas", rounded_);
    settings_.SetBool("barra_plegada", barCollapsed_);
    settings_.SetBool("barra_visible", barVisible_);
    for (int i = 1; i < (int)HotkeyId::Count; ++i)
        if (!settings_.Has(kHotkeyKey[i])) settings_.Set(kHotkeyKey[i], core::FormatHotkey(hotkeys_[i]));
    if (!settings_.Has("idioma")) settings_.Set("idioma", lang_);
    if (!settings_.Has("tinta_segundos")) settings_.SetDouble("tinta_segundos", 2.5);
    if (!settings_.Has("tinta_fundido")) settings_.SetDouble("tinta_fundido", 0.6);
    std::string text =
        "# Ajustes de Pizarra. Se aplican al guardar este archivo.\n"
        "# Atajos: Ctrl, Alt o Win, más una letra, un dígito o F1..F24. Ejemplo: atajo_dibujar=Ctrl+Alt+D\n"
        "# idioma=es o en. grosor=2..16 (píxeles a 720p). tinta_segundos: espera de la tinta temporal.\n" +
        settings_.Serialize();
    if (text == lastSettingsText_) return;
    if (WriteFileUtf8(settingsPath_, text)) lastSettingsText_ = text;
}

void App::ReloadSettingsIfChanged() {
    std::string text;
    if (settingsPath_.empty() || !ReadFileUtf8(settingsPath_, &text) || text == lastSettingsText_) return;
    Log("Ajustes cambiados fuera: se recargan");
    LoadSettings();
    ApplySettings(true);
}

void App::ApplySettings(bool warnHotkeys) {
    RegisterHotkeys(warnHotkeys);
    UpdateCursor();
    if (bar_) {
        bar_->SetCollapsed(barCollapsed_);
        bar_->Show(barVisible_);
        bar_->Refresh();
    }
}

void App::FirstUse() {
    if (settings_.GetBool("aviso_visto", false)) return;
    bar_->Notify(Fmt(S::FirstUse, HotkeyText(HotkeyId::Draw)), 15000);
    settings_.SetBool("aviso_visto", true);
    SaveSettings();
}

std::wstring App::HotkeyText(HotkeyId id) const { return FromUtf8(core::FormatHotkey(hotkeys_[(int)id])); }

bool App::BarPosFor(const wchar_t* device, POINT* p) const {
    std::string v = settings_.Get("barra_pos_" + ToUtf8(device));
    int x, y;
    if (v.empty() || sscanf(v.c_str(), "%d,%d", &x, &y) != 2) return false;
    *p = {x, y};
    return true;
}

void App::SaveBarPos(HWND bar) {
    RECT r;
    GetWindowRect(bar, &r);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST), &mi);
    char v[64];
    snprintf(v, sizeof v, "%ld,%ld", r.left - mi.rcMonitor.left, r.top - mi.rcMonitor.top);
    settings_.Set("barra_pos_" + ToUtf8(mi.szDevice), v);
    SaveSettings();
}

void App::OpenSettingsFile() {
    if (settingsPath_.empty()) return;
    lastSettingsText_.clear();  // fuerza la escritura aunque no haya cambios
    SaveSettings();
    ShellExecuteW(nullptr, L"open", settingsPath_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------- atajos globales

void App::RegisterHotkeys(bool warn) {
    std::wstring busy;
    for (int i = 1; i < (int)HotkeyId::Count; ++i) {
        UnregisterHotKey(hwnd_, i);
        const core::HotkeySpec& h = hotkeys_[i];
        UINT mods = MOD_NOREPEAT | (h.ctrl ? MOD_CONTROL : 0) | (h.alt ? MOD_ALT : 0) | (h.shift ? MOD_SHIFT : 0) |
                    (h.win ? MOD_WIN : 0);
        hotkeyOk_[i] = RegisterHotKey(hwnd_, i, mods, VirtualKey(h.key));
        if (!hotkeyOk_[i]) {
            Log("Atajo %s ocupado (%lu)", kHotkeyKey[i], GetLastError());
            if (!busy.empty()) busy += L", ";
            busy += HotkeyText((HotkeyId)i);
        }
    }
    if (warn && !busy.empty() && bar_) bar_->Notify(Fmt(S::HotkeyBusy, busy), 12000);
}

void App::OnHotkey(HotkeyId id) {
    switch (id) {
    case HotkeyId::Draw:
        if (Drawing()) {
            LeaveDraw();
            return;
        }
        POINT c;
        GetCursorPos(&c);
        EnterDraw(MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST));
        if (!Drawing()) return;
        // RegisterHotKey no avisa al soltar: se consulta la tecla hasta que se suelte.
        hotkeyDownAt_ = NowSeconds();
        polling_ = true;
        StartTimer(hwnd_, kTimerPoll, 30);
        break;
    case HotkeyId::Hide:
        SetHidden(!hidden_);
        break;
    case HotkeyId::Clear:
        ClearAll();
        break;
    default:
        break;
    }
}

void App::PollMomentary() {
    UINT vk = VirtualKey(hotkeys_[(int)HotkeyId::Draw].key);
    if (GetAsyncKeyState(vk) & 0x8000) return;
    StopTimer(hwnd_, kTimerPoll);
    polling_ = false;
    if (!Drawing() || NowSeconds() - hotkeyDownAt_ < kTapSeconds) return;  // pulsación corta: se queda dibujando
    if (stroking_) leaveAfterStroke_ = true;
    else LeaveDraw();
}

// ---------------------------------------------------------------- monitores y lienzos

void App::RefreshMonitors() {
    struct Found {
        HMONITOR h;
        std::wstring device;
        RECT rect;
    };
    std::vector<Found> found;
    EnumDisplayMonitors(nullptr, nullptr,
                        [](HMONITOR h, HDC, LPRECT, LPARAM l) -> BOOL {
                            MONITORINFOEXW mi{};
                            mi.cbSize = sizeof mi;
                            if (GetMonitorInfoW(h, &mi)) ((std::vector<Found>*)l)->push_back({h, mi.szDevice, mi.rcMonitor});
                            return TRUE;
                        },
                        (LPARAM)&found);
    std::vector<Monitor> next;
    for (const Found& f : found) {
        auto name = std::find(surfaceNames_.begin(), surfaceNames_.end(), f.device);
        int surface = (int)(name - surfaceNames_.begin());
        if (name == surfaceNames_.end()) surfaceNames_.push_back(f.device);
        Monitor m{surface, f.device, f.h, f.rect, nullptr};
        for (Monitor& old : monitors_)
            if (old.surface == surface && old.canvas) {
                if (EqualRect(&old.rect, &f.rect)) m.canvas = std::move(old.canvas);
                else old.canvas->Destroy();  // cambió de tamaño o de sitio: se rehace
                old.canvas.reset();
            }
        next.push_back(std::move(m));
    }
    for (Monitor& old : monitors_)
        if (old.canvas) old.canvas->Destroy();  // monitor desconectado; sus trazos vuelven si se reconecta
    monitors_ = std::move(next);
    if (Drawing() && (!MonitorFor(drawSurface_) || !MonitorFor(drawSurface_)->canvas)) {
        drawSurface_ = -1;
        stroking_ = false;
        strokeCanvas_ = nullptr;
    }
    for (Monitor& m : monitors_)
        if (scene_.HasStrokes(m.surface)) EnsureCanvas(m);
    if (bar_ && bar_->Exists()) bar_->PlaceOnMonitor(MonitorFromWindow(bar_->Hwnd(), MONITOR_DEFAULTTONEAREST));
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
}

App::Monitor* App::MonitorFor(int surface) {
    for (Monitor& m : monitors_)
        if (m.surface == surface) return &m;
    return nullptr;
}

App::Monitor* App::MonitorAt(POINT p) {
    HMONITOR h = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    for (Monitor& m : monitors_)
        if (m.handle == h) return &m;
    return nullptr;
}

Canvas* App::EnsureCanvas(Monitor& m) {
    if (m.canvas) return m.canvas.get();
    auto c = std::make_unique<Canvas>();
    if (!c->Create(m.surface, m.rect, hidden_)) {
        c->Destroy();
        return nullptr;
    }
    c->RedrawAll(scene_);
    m.canvas = std::move(c);
    if (bar_) bar_->RaiseAll();  // la barra, siempre por encima del lienzo
    return m.canvas.get();
}

void App::ReleaseIdleCanvases() {
    // Sin anotaciones y en modo ratón, el lienzo se destruye y libera sus texturas.
    for (Monitor& m : monitors_)
        if (m.canvas && m.surface != drawSurface_ && !scene_.HasStrokes(m.surface)) {
            m.canvas->Destroy();
            m.canvas.reset();
        }
}

int App::CanvasCount() const {
    int n = 0;
    for (const Monitor& m : monitors_) n += m.canvas ? 1 : 0;
    return n;
}

float App::WidthPxFor(int surface) const {
    for (const Monitor& m : monitors_)
        if (m.surface == surface)
            return core::WidthPx((float)widthRef_, m.rect.right - m.rect.left, m.rect.bottom - m.rect.top);
    return widthRef_ * 1.5f;
}

void App::RaiseAll() {
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->Raise();
    if (bar_) bar_->RaiseAll();
}

// ---------------------------------------------------------------- modos

void App::ToggleDraw() {
    if (Drawing()) {
        LeaveDraw();
        return;
    }
    POINT c;
    GetCursorPos(&c);
    EnterDraw(MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST));
}

void App::EnterDraw(HMONITOR h) {
    Monitor* m = nullptr;
    for (Monitor& x : monitors_)
        if (x.handle == h) m = &x;
    if (!m) {
        RefreshMonitors();
        for (Monitor& x : monitors_)
            if (x.handle == h) m = &x;
    }
    if (!m) return;
    if (Drawing()) LeaveDraw();
    HWND fg = GetForegroundWindow();
    if (fg && !IsOurWindow(fg)) prevForeground_ = fg;
    if (hidden_) SetHidden(false);
    Canvas* c = EnsureCanvas(*m);
    if (!c) return;
    drawSurface_ = m->surface;
    c->SetDrawMode(true);
    RaiseAll();
    if (bar_) bar_->CloseTransient();
    // El lienzo toma el teclado (Esc, Ctrl+Z, 1-4...). Al salir, el foco vuelve a la ventana anterior.
    SetForegroundWindow(c->Hwnd());
    UpdateCursor();
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
    Log("Modo dibujo en el monitor %d", m->surface);
}

void App::LeaveDraw() {
    if (!Drawing()) return;
    if (stroking_) PointerUp(strokeCanvas_);
    leaveAfterStroke_ = false;
    if (polling_) {
        StopTimer(hwnd_, kTimerPoll);
        polling_ = false;
    }
    Monitor* m = MonitorFor(drawSurface_);
    drawSurface_ = -1;
    if (m && m->canvas) m->canvas->SetDrawMode(false);
    if (prevForeground_ && IsWindow(prevForeground_)) SetForegroundWindow(prevForeground_);
    prevForeground_ = nullptr;
    ReleaseIdleCanvases();
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
    Log("Modo ratón");
}

void App::SetHidden(bool on) {
    if (on && Drawing()) LeaveDraw();
    hidden_ = on;
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->SetHidden(on);
    if (bar_) bar_->Refresh();
}

// ---------------------------------------------------------------- herramientas

void App::SetTool(core::Tool t, bool fromUi) {
    tool_ = t;
    if (fromUi && !Drawing()) ToggleDraw();  // elegir herramienta en la barra es querer dibujar
    UpdateCursor();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetColor(int i, bool fromUi) {
    colorIndex_ = std::clamp(i, 0, 5);
    if (fromUi && !Drawing()) ToggleDraw();
    UpdateCursor();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetWidth(int ref) {
    int w = std::clamp(ref, 2, 16);
    if (w == widthRef_) return;
    widthRef_ = w;
    UpdateCursor();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetTemporal(bool on) {
    temporal_ = on;
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetRounded(bool on) {
    rounded_ = on;
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::ShowBar(bool show) {
    barVisible_ = show;
    if (bar_) {
        if (!show) bar_->CloseTransient();
        bar_->Show(show);
    }
    SaveSettings();
}

void App::SetBarCollapsed(bool c) {
    barCollapsed_ = c;
    if (bar_) bar_->SetCollapsed(c);
    SaveSettings();
}

void App::Quit() { PostQuitMessage(0); }

void App::ExcludeFailed() {
    if (excludeWarned_) return;
    excludeWarned_ = true;
    PostMessageW(hwnd_, WM_APP_WARN, 0, 0);
}

// ---------------------------------------------------------------- historial

void App::Apply(const std::vector<core::Change>& changes) {
    for (const core::Change& ch : changes) {
        Monitor* m = MonitorFor(ch.surface);
        if (!m) continue;  // monitor desconectado
        if (!m->canvas) {
            EnsureCanvas(*m);  // lo pinta todo
            continue;
        }
        m->canvas->Redraw(ch.temporal, ch.box, scene_);
    }
    KeepGeometryOf(scene_.Strokes());
    ReleaseIdleCanvases();
}

void App::AfterHistoryChange() {
    if (!scene_.HasTemporal() && ink_.At(NowSeconds()) != core::InkFade::Phase::Idle && !stroking_) {
        ink_.Reset();
        StopTimer(hwnd_, kTimerInk);
        if (fading_)
            for (Monitor& m : monitors_)
                if (m.canvas) m.canvas->ResetTemporalOpacity();
        fading_ = false;
    }
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
}

void App::Undo() {
    if (stroking_) return;
    std::vector<core::Change> ch;
    if (scene_.Undo(&ch)) Apply(ch);
    AfterHistoryChange();
}

void App::Redo() {
    if (stroking_) return;
    std::vector<core::Change> ch;
    if (scene_.Redo(&ch)) Apply(ch);
    AfterHistoryChange();
}

void App::ClearAll() {
    if (stroking_) return;
    std::vector<core::Change> ch;
    if (scene_.ClearAll(&ch)) Apply(ch);
    AfterHistoryChange();
}

bool App::AddStrokeForTest(int surface, core::Stroke s) {
    if (!MonitorFor(surface)) return false;
    s.surface = surface;
    std::vector<core::Change> ch;
    scene_.Add(std::move(s), &ch);
    Apply(ch);
    if (scene_.HasTemporal()) {
        ink_.StrokeEnded(NowSeconds());
        ScheduleInk();
    }
    AfterHistoryChange();
    return true;
}

// ---------------------------------------------------------------- tinta temporal

void App::SetFadeTimes(double hold, double fade) { ink_.Configure(hold, fade); }

bool App::InkActive() const { return ink_.At(NowSeconds()) != core::InkFade::Phase::Idle; }

void App::ScheduleInk() {
    StopTimer(hwnd_, kTimerInk);
    double t = ink_.NextEventIn(NowSeconds());
    if (t < 0) return;
    StartTimer(hwnd_, kTimerInk, (UINT)std::max(1.0, std::ceil(t * 1000)));
}

void App::OnInkTimer() {
    StopTimer(hwnd_, kTimerInk);
    double now = NowSeconds();
    switch (ink_.At(now)) {
    case core::InkFade::Phase::Fading:
        if (!fading_ && !ReduceAnimations()) {
            // DWM hace el fundido: ni repintados ni temporizadores mientras dura.
            fading_ = true;
            float from = (float)ink_.Opacity(now);
            double left = ink_.NextEventIn(now);
            for (Monitor& m : monitors_)
                if (m.canvas) m.canvas->FadeTemporal(from, left);
            g_gfx.Commit();
            ScheduleInk();
            return;
        }
        if (!ReduceAnimations()) {
            ScheduleInk();
            return;
        }
        [[fallthrough]];
    case core::InkFade::Phase::Done: {
        std::vector<core::Change> ch;
        scene_.ExpireTemporal(&ch);
        for (Monitor& m : monitors_)
            if (m.canvas) {
                m.canvas->ClearTemporal();
                m.canvas->ResetTemporalOpacity();
            }
        ink_.Reset();
        fading_ = false;
        KeepGeometryOf(scene_.Strokes());
        ReleaseIdleCanvases();
        g_gfx.Commit();
        if (bar_) bar_->Refresh();
        break;
    }
    case core::InkFade::Phase::Waiting:
        ScheduleInk();
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------- trazo en curso

void App::PointerDown(Canvas* c, Pt p) {
    if (!Drawing() || c->Surface() != drawSurface_ || stroking_) return;
    if (bar_) bar_->CloseTransient();
    Monitor* m = MonitorFor(c->Surface());
    if (!m) return;
    int mw = m->rect.right - m->rect.left, mh = m->rect.bottom - m->rect.top;
    float w = WidthPxFor(c->Surface());
    live_ = core::Stroke{};
    live_.surface = c->Surface();
    live_.tool = tool_;
    live_.color = Color();
    live_.width = tool_ == core::Tool::Highlighter ? w * 3 : w;
    live_.border = tool_ == core::Tool::Highlighter ? 0 : core::BorderPx(w, mw, mh);
    live_.rounded = rounded_;
    live_.temporal = temporal_;
    live_.pts = {p};
    stroking_ = true;
    strokeCanvas_ = c;
    liveDrawn_ = {};
    liveRendered_ = 0;
    if (temporal_) {
        ink_.StrokeStarted();  // mientras se dibuja, el reloj no corre
        StopTimer(hwnd_, kTimerInk);
        if (fading_) {
            fading_ = false;
            for (Monitor& x : monitors_)
                if (x.canvas) x.canvas->ResetTemporalOpacity();
        }
    }
    RenderLive();
}

void App::PointerMove(Canvas* c, const std::vector<Pt>& pts) {
    if (!stroking_ || c != strokeCanvas_) return;
    for (Pt p : pts) {
        switch (live_.tool) {
        case core::Tool::Rect:
            if (live_.pts.size() == 1) live_.pts.push_back(p);
            else live_.pts.back() = p;
            break;
        case core::Tool::Arrow:
            if (core::AcceptPoint(live_.pts, p, 2.f)) live_.pts.push_back(p);
            break;
        default:
            if (core::AcceptPoint(live_.pts, p, 1.f)) live_.pts.push_back(p);
            break;
        }
    }
    if (!renderPending_) {
        renderPending_ = true;
        PostMessageW(hwnd_, WM_APP_RENDER, 0, 0);
    }
}

void App::RenderLive() {
    renderPending_ = false;
    if (!stroking_ || !strokeCanvas_) return;
    Box dirty;
    if (live_.tool == core::Tool::Pen || live_.tool == core::Tool::Highlighter) {
        // Solo cambia el final: los últimos puntos (el suavizado depende de los vecinos).
        size_t from = liveRendered_ > 3 ? liveRendered_ - 3 : 0;
        std::vector<Pt> tail(live_.pts.begin() + from, live_.pts.end());
        dirty = core::Inflate(core::Bounds(tail), live_.width / 2 + live_.border + 2);
    } else {
        dirty = core::Union(liveDrawn_, core::StrokeBounds(live_));
    }
    liveRendered_ = live_.pts.size();
    liveDrawn_ = core::Union(liveDrawn_, dirty);
    strokeCanvas_->DrawLive(live_, dirty);
    g_gfx.Commit();
    DwmFlush();  // como mucho un pintado por fotograma
}

void App::PointerUp(Canvas* c) {
    if (!stroking_ || c != strokeCanvas_) return;
    stroking_ = false;
    renderPending_ = false;
    strokeCanvas_ = nullptr;
    c->ClearLive();
    bool valid = !live_.pts.empty();
    if (live_.tool == core::Tool::Arrow) valid = core::Dist(live_.pts.front(), live_.pts.back()) >= 4;
    if (live_.tool == core::Tool::Rect)
        valid = live_.pts.size() >= 2 && (std::fabs(live_.pts[0].x - live_.pts[1].x) >= 3 ||
                                          std::fabs(live_.pts[0].y - live_.pts[1].y) >= 3);
    std::vector<core::Change> ch;
    if (valid) {
        scene_.Add(live_, &ch);
        Apply(ch);  // en el mismo Commit que borra la capa del trazo en curso: sin parpadeo
    }
    if (live_.temporal) {
        if (scene_.HasTemporal()) {
            ink_.StrokeEnded(NowSeconds());
            ScheduleInk();
        } else {
            ink_.Reset();
        }
    }
    live_.pts.clear();
    AfterHistoryChange();
    if (leaveAfterStroke_) {
        leaveAfterStroke_ = false;
        LeaveDraw();
    }
}

void App::Wheel(int delta) { SetWidth(widthRef_ + (delta > 0 ? 1 : -1)); }

// ---------------------------------------------------------------- cursor y teclado

HCURSOR App::Cursor() {
    if (!cursor_) UpdateCursor();
    return cursor_ ? cursor_ : LoadCursorW(nullptr, IDC_CROSS);
}

void App::UpdateCursor() {
    int surface = Drawing() ? drawSurface_ : 0;
    float d = WidthPxFor(surface) * (tool_ == core::Tool::Highlighter ? 3 : 1);
    int key = (int)std::lround(d * 4) * 1000 + colorIndex_ * 10 + (int)tool_;
    if (key == cursorKey_ && cursor_) return;
    HCURSOR old = cursor_;
    cursor_ = MakeWidthCursor(d, Color());
    cursorKey_ = key;
    if (Drawing()) {
        POINT p;
        GetCursorPos(&p);
        Monitor* m = MonitorFor(drawSurface_);
        if (m && m->canvas && WindowFromPoint(p) == m->canvas->Hwnd()) SetCursor(cursor_);
    }
    if (old) DestroyCursor(old);
}

bool App::Key(UINT vk) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    switch (vk) {
    case VK_ESCAPE:
        if (bar_ && bar_->menu.Visible()) bar_->menu.Close();
        else LeaveDraw();
        return true;
    case 'Z':
        if (ctrl) Undo();
        return ctrl;
    case 'Y':
        if (ctrl) Redo();
        return ctrl;
    case 'T':
        if (ctrl) return false;
        SetTemporal(!temporal_);
        return true;
    case VK_DELETE:
        ClearAll();
        return true;
    }
    if (!ctrl && vk >= '1' && vk <= '4') {
        SetTool((core::Tool)(vk - '1'), false);
        return true;
    }
    if (!ctrl && vk >= VK_NUMPAD1 && vk <= VK_NUMPAD4) {
        SetTool((core::Tool)(vk - VK_NUMPAD1), false);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- bandeja

void App::AddTrayIcon() {
    NOTIFYICONDATAW nid{sizeof nid};
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    nid.hIcon = MakeAppIcon(size);
    wcscpy_s(nid.szTip, L"Pizarra");
    Shell_NotifyIconW(NIM_DELETE, &nid);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) Log("Shell_NotifyIcon(NIM_ADD) falló");
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    if (nid.hIcon) DestroyIcon(nid.hIcon);
}

bool App::Autostart() const {
    wchar_t v[MAX_PATH * 2];
    DWORD size = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Pizarra", RRF_RT_REG_SZ, nullptr, v, &size) == ERROR_SUCCESS;
}

void App::SetAutostart(bool on) {
    if (on) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
        RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Pizarra", REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * 2));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, L"Pizarra");
    }
}

void App::ShowTrayMenu() {
    enum { IdBar = 1, IdAutostart, IdSettings, IdQuit };
    HMENU menu = CreatePopupMenu();
    bool barShown = bar_ && bar_->Visible();
    AppendMenuW(menu, MF_STRING, IdBar, Tx(barShown ? S::TrayHideBar : S::TrayShowBar));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (Autostart() ? MF_CHECKED : 0), IdAutostart, Tx(S::TrayAutostart));
    AppendMenuW(menu, MF_STRING, IdSettings, Tx(S::MenuSettings));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IdQuit, Tx(S::MenuQuit));
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(hwnd_);  // si no, el menú no se cierra al hacer clic fuera
    int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    switch (cmd) {
    case IdBar: ShowBar(!barShown); break;
    case IdAutostart: SetAutostart(!Autostart()); break;
    case IdSettings: OpenSettingsFile(); break;
    case IdQuit: Quit(); break;
    }
}

// ---------------------------------------------------------------- mensajes

LRESULT CALLBACK App::Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!g_app.hwnd_) g_app.hwnd_ = h;
    return g_app.HandleMessage(m, w, l);
}

LRESULT App::HandleMessage(UINT m, WPARAM w, LPARAM l) {
    if (m == taskbarCreated_ && taskbarCreated_) {  // el explorador se ha reiniciado
        AddTrayIcon();
        return 0;
    }
    switch (m) {
    case WM_HOTKEY:
        OnHotkey((HotkeyId)w);
        return 0;
    case WM_TIMER:
        switch (w) {
        case kTimerInk: OnInkTimer(); break;
        case kTimerPoll: PollMomentary(); break;
        case kTimerDisplay:
            StopTimer(hwnd_, kTimerDisplay);
            RefreshMonitors();
            break;
        case kTimerRecover:
            StopTimer(hwnd_, kTimerRecover);
            g_deviceLost = true;
            break;
        }
        return 0;
    case WM_APP_RENDER:
        RenderLive();
        return 0;
    case WM_APP_TRAY:
        switch (LOWORD(l)) {
        case WM_CONTEXTMENU:
            ShowTrayMenu();
            break;
        case NIN_SELECT:
        case NIN_KEYSELECT:
            if (barCollapsed_) SetBarCollapsed(false);
            ShowBar(!(bar_ && bar_->Visible()));
            break;
        }
        return 0;
    case WM_APP_SHOWBAR:
        if (barCollapsed_) SetBarCollapsed(false);
        ShowBar(true);
        return 0;
    case WM_APP_WARN:
        if (bar_) bar_->Notify(Tx(S::ExcludeFailed), 10000);
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        StartTimer(hwnd_, kTimerDisplay, 400);  // llegan varios seguidos: se agrupan
        return 0;
    case WM_SETTINGCHANGE:
        if (w == SPI_SETWORKAREA) StartTimer(hwnd_, kTimerDisplay, 400);
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_APMRESUMEAUTOMATIC && g_gfx.Lost()) g_deviceLost = true;
        return TRUE;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (w) SaveSettings();
        return 0;
    }
    return DefWindowProcW(hwnd_, m, w, l);
}
