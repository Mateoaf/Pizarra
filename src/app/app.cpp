#include "app/app.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/bar.h"
#include "app/radial.h"
#include "app/canvas.h"
#include "app/gfx.h"
#include "app/icons.h"
#include "app/mirror.h"
#include "core/keys.h"
#include "app/notes.h"
#include "app/render.h"
#include "app/selftest.h"
#include "app/settingswin.h"
#include "app/text.h"
#include "app/viewer.h"

using core::Box;
using core::Pt;

App g_app;
bool g_deviceLostFlag() { return g_deviceLost; }

// Amarillo, cian, verde, naranja, blanco y negro. Sin rojo fino: se emborrona al comprimir.
const uint32_t kPalette[6] = {0xFFFFD60A, 0xFF00D8FF, 0xFF3DDC5A, 0xFFFF8A00, 0xFFFFFFFF, 0xFF111111};
// Colores vivos y legibles a 720p sobre fondos claros y oscuros (con el borde de contraste).
const uint32_t kPresetColors[18] = {0xFFFFD60A, 0xFFFFB300, 0xFFFF8A00, 0xFFFF3B30, 0xFFFF2D92, 0xFFBF5AF2,
                                    0xFF7D7AFF, 0xFF0A84FF, 0xFF00D8FF, 0xFF30D5C8, 0xFF3DDC5A, 0xFFA6E22E,
                                    0xFFFFFFFF, 0xFFC7C7CC, 0xFF8E8E93, 0xFF48484A, 0xFF111111, 0xFFA2845E};

namespace {

constexpr UINT kTrayId = 1;
constexpr double kTapSeconds = 0.35;  // pulsación más corta: alterna; más larga: dibujo momentáneo
const wchar_t kMainClass[] = L"PizarraPrincipal";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

const char* const kHotkeyKey[] = {"",           "atajo_dibujar", "atajo_foco",    "atajo_ocultar",
                                  "atajo_borrar", "atajo_zoom",    "atajo_pizarra", "atajo_notas",
                                  "atajo_laser"};
const char* const kHotkeyDefault[] = {"",           "Ctrl+Alt+D", "Ctrl+Alt+F", "Ctrl+Alt+H", "Ctrl+Alt+B",
                                      "Ctrl+Alt+Z", "Ctrl+Alt+K", "Ctrl+Alt+N", "Ctrl+Alt+L"};
static_assert(sizeof kHotkeyDefault / sizeof kHotkeyDefault[0] == (size_t)HotkeyId::Count, "un atajo sin tecla");
static_assert(sizeof kHotkeyKey / sizeof kHotkeyKey[0] == (size_t)HotkeyId::Count, "un atajo sin nombre");
const char* const kBoardStyle[] = {"oscura", "clara", "translucida"};

UINT VirtualKey(const std::string& key) {
    if (key.size() == 1) return (UINT)(unsigned char)key[0];  // letra o dígito, en mayúsculas
    if (key.size() >= 2 && key[0] == 'F') return VK_F1 + std::atoi(key.c_str() + 1) - 1;
    return 0;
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
    UpdateRawInput();  // resaltar clics y halo, si están puestos
    SetRawKeyboard(keysOn_);
    FollowHalo();
    int code = selftest_ ? RunSelfTest(opt.report) : Loop();

    notes_.reset();  // guarda las notas
    viewer_.reset();
    mirror_.reset();
    StopCountdown();
    StopLiveZoom(false);
    if (Drawing()) LeaveDraw();
    ExitSpace(false);
    SetFocus(false);
    if (radial_) radial_->Destroy();
    radial_.reset();
    if (cropFrame_) cropFrame_->Destroy();
    cropFrame_.reset();
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->Destroy();
    monitors_.clear();
    SyncZOrderHook();
    if (bar_) bar_->DestroyAll();
    bar_.reset();
    SettingsClosed();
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
    // Tiempo de arranque: desde que Windows crea el proceso hasta que la app espera mensajes con la barra, la
    // bandeja y los atajos ya puestos (lo mide tests\medidas.ps1; el objetivo es menos de 0,5 s).
    FILETIME created, exited, kernel, user, now;
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        GetSystemTimePreciseAsFileTime(&now);
        auto u64 = [](FILETIME f) { return ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime; };
        Log("Lista en %.0f ms", (u64(now) - u64(created)) / 10000.0);
    }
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
    radial_ = std::make_unique<Radial>();
    cropFrame_ = std::make_unique<CropFrame>();
    g_gfx.Commit();
    return true;
}

void App::RecoverDevice() {
    g_deviceLost = false;
    Log("Dispositivo gráfico perdido: se reconstruye");
    bool wasDrawing = Drawing();
    HMONITOR drawMon = wasDrawing && MonitorFor(drawSurface_) ? MonitorFor(drawSurface_)->handle : nullptr;
    // El espacio no sobrevive al dispositivo (la imagen congelada se pierde); la pizarra se vuelve a abrir.
    bool wasBoard = space_ == Space::Board, leaves = spaceLeavesDraw_;
    if (space_ != Space::Screen) {
        spaceLeavesDraw_ = false;
        ExitSpace(false);
    }
    StopTimer(hwnd_, kTimerAnim);
    dropSurface_ = -1;
    clockShown_ = -1;
    clockDrawn_ = {};
    drag_ = Drag::None;
    dragCanvas_ = nullptr;
    StopTimer(hwnd_, kTimerSmart);
    if (editing_) FinishText();
    ClearLaserTrail();
    bool focus = focusOn_;
    focusSurface_ = -1;
    if (radial_) radial_->Destroy();
    if (cropFrame_) cropFrame_->Destroy();
    cropArmed_ = false;
    drawSurface_ = -1;
    // Los lienzos viejos siguen en pantalla hasta que se ven los nuevos: la censura no deja ni un fotograma
    // sin tapar (si el dispositivo se perdió de verdad, su contenido puede haberse ido ya; ver DECISIONES.md).
    std::vector<std::unique_ptr<Canvas>> old;
    for (Monitor& m : monitors_)
        if (m.canvas) {
            m.canvas->SetDrawMode(false);
            old.push_back(std::move(m.canvas));
        }
    auto dropOld = [&] {
        for (auto& c : old) c->Destroy();
        old.clear();
    };
    if (bar_) bar_->DestroyAll();
    bar_.reset();
    radial_.reset();
    cropFrame_.reset();
    ReleaseRenderResources();
    ui::ReleaseResources();
    g_gfx.Release();
    if (!InitGraphics()) {
        Log("No se han podido recrear los gráficos; se reintenta en 1 s");
        g_gfx.Release();
        bar_.reset();
        radial_.reset();
        cropFrame_.reset();
        dropOld();
        StartTimer(hwnd_, kTimerRecover, 1000);
        return;
    }
    for (Monitor& m : monitors_)
        if (scene_.HasStrokes(m.surface)) EnsureCanvas(m);
    if (wasDrawing && drawMon) EnterDraw(drawMon);
    if (wasBoard && Drawing() && EnterSpace(Space::Board, false)) spaceLeavesDraw_ = leaves;
    if (clockSurface_ >= 0) {
        if (Monitor* cm = MonitorFor(clockSurface_)) EnsureCanvas(*cm);
        RenderClock();
    }
    if (focus) FollowFocus();
    if (mirror_) mirror_->Rebind();  // sus visuales eran del dispositivo anterior
    if (settingsWin_ && !settingsWin_->RecreateGraphics()) settingsWin_.reset();
    RenderOverlay();
    g_gfx.Commit();
    if (!old.empty()) {
        DwmFlush();
        DwmFlush();
        dropOld();
    }
}

LONG WINAPI App::CrashFilter(EXCEPTION_POINTERS* e) {
    // Si algo falla, la pantalla no puede quedarse ampliada, ni el lienzo tapándola o bloqueando clics.
    ResetMagnifierNow();
    for (Monitor& m : g_app.monitors_)
        if (m.canvas && m.canvas->Hwnd()) ShowWindow(m.canvas->Hwnd(), SW_HIDE);
    // Código y dirección relativa al ejecutable (se traduce con build\Pizarra.map): nada del usuario.
    unsigned long long off = 0;
    if (e && e->ExceptionRecord)
        off = (unsigned long long)((char*)e->ExceptionRecord->ExceptionAddress - (char*)GetModuleHandleW(nullptr));
    Log("FALLO 0x%08lX en +0x%llX", e && e->ExceptionRecord ? e->ExceptionRecord->ExceptionCode : 0, off);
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
    // Paleta: «colores=#FFD60A,#00D8FF,...». Lo que falte o no se entienda, el de serie.
    for (int i = 0; i < 6; ++i) palette_[i] = kPalette[i];
    {
        std::string list = settings_.Get("colores");
        for (int i = 0, at = 0; i < 6 && at < (int)list.size(); ++i) {
            size_t comma = list.find(',', at);
            std::string item = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
            unsigned v = 0;
            if (item.size() == 7 && item[0] == '#' && sscanf(item.c_str() + 1, "%6x", &v) == 1) palette_[i] = 0xFF000000 | v;
            if (comma == std::string::npos) break;
            at = (int)comma + 1;
        }
    }
    widthRef_ = std::clamp(settings_.GetInt("grosor", 4), 2, 16);
    tool_ = (core::Tool)std::clamp(settings_.GetInt("herramienta", 0), 0, (int)core::Tool::Count - 1);
    temporal_ = settings_.GetBool("tinta_temporal", false);
    rounded_ = settings_.GetBool("esquinas_redondeadas", true);
    barCollapsed_ = settings_.GetBool("barra_plegada", false);
    barVisible_ = settings_.GetBool("barra_visible", true);
    focusRect_ = settings_.GetBool("foco_rectangular", false);
    focusSizeRef_ = std::clamp(settings_.GetInt("foco_tamano", 240), 80, 600);
    textMono_ = settings_.GetBool("texto_monoespaciado", false);
    textBackground_ = settings_.GetBool("texto_fondo", false);
    clicksOn_ = settings_.GetBool("resaltar_clics", false);
    haloOn_ = settings_.GetBool("halo_cursor", false);
    keysOn_ = settings_.GetBool("mostrar_atajos", false);
    std::string style = settings_.Get("pizarra_fondo", "oscura");
    boardStyle_ = BoardStyle::Dark;
    for (int i = 0; i < 3; ++i)
        if (style == kBoardStyle[i]) boardStyle_ = (BoardStyle)i;
    boardGrid_ = settings_.GetBool("pizarra_cuadricula", false);
    countdownCustom_ = std::clamp(settings_.GetInt("cuenta_atras_minutos", 15), 1, 180);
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
    settings_.SetInt("color", colorIndex_);
    settings_.SetInt("grosor", widthRef_);
    {
        std::string list;
        for (int i = 0; i < 6; ++i) {
            char c[16];
            snprintf(c, sizeof c, "%s#%06X", i ? "," : "", palette_[i] & 0xFFFFFF);
            list += c;
        }
        settings_.Set("colores", list);
    }
    settings_.SetInt("herramienta", (int)tool_);
    settings_.SetBool("tinta_temporal", temporal_);
    settings_.SetBool("esquinas_redondeadas", rounded_);
    settings_.SetBool("barra_plegada", barCollapsed_);
    settings_.SetBool("barra_visible", barVisible_);
    settings_.SetBool("foco_rectangular", focusRect_);
    settings_.SetInt("foco_tamano", focusSizeRef_);
    settings_.SetBool("texto_monoespaciado", textMono_);
    settings_.SetBool("texto_fondo", textBackground_);
    settings_.SetBool("resaltar_clics", clicksOn_);
    settings_.SetBool("halo_cursor", haloOn_);
    settings_.SetBool("mostrar_atajos", keysOn_);
    settings_.Set("pizarra_fondo", kBoardStyle[(int)boardStyle_]);
    settings_.SetBool("pizarra_cuadricula", boardGrid_);
    if (!settings_.Has("cuenta_atras_minutos")) settings_.SetInt("cuenta_atras_minutos", countdownCustom_);
    for (int i = 1; i < (int)HotkeyId::Count; ++i)
        if (!settings_.Has(kHotkeyKey[i])) settings_.Set(kHotkeyKey[i], core::FormatHotkey(hotkeys_[i]));
    if (!settings_.Has("idioma")) settings_.Set("idioma", lang_);
    if (!settings_.Has("tinta_segundos")) settings_.SetDouble("tinta_segundos", 2.5);
    if (!settings_.Has("tinta_fundido")) settings_.SetDouble("tinta_fundido", 0.6);
    if (settingsPath_.empty()) return;  // la prueba: solo en memoria
    std::string text =
        "# Ajustes de Pizarra. Se aplican al guardar este archivo.\n"
        "# Atajos: Ctrl, Alt o Win, más una letra, un dígito o F1..F24. Ejemplo: atajo_dibujar=Ctrl+Alt+D\n"
        "# idioma=es o en. grosor=2..16 (píxeles a 720p). tinta_segundos: espera de la tinta temporal.\n"
        "# colores: los seis de la paleta, #RRGGBB separados por comas. Todo se cambia también en Ajustes.\n" +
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
    if (!hotkeysSuspended_) RegisterHotkeys(warnHotkeys);
    if (settingsWin_) settingsWin_->Invalidate();
    UpdateRawInput();
    SetRawKeyboard(keysOn_);
    FollowHalo();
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

// ---------------------------------------------------------------- ventana de ajustes

void App::OpenSettings() {
    ReloadSettingsIfChanged();  // por si se ha tocado el archivo a mano
    if (!settingsWin_) settingsWin_ = std::make_unique<SettingsWindow>();
    if (!settingsWin_->Open()) {
        settingsWin_.reset();
        OpenSettingsFile();  // sin ventana, al menos el archivo
    }
}

void App::SettingsClosed() {
    if (!settingsWin_) return;
    settingsWin_->Destroy();
    settingsWin_.reset();
    SuspendHotkeys(false);
}

bool App::SettingsVisible() const { return settingsWin_ && settingsWin_->Visible(); }

// ---------------------------------------------------------------- cambios desde la ventana de ajustes

void App::SetSpanish(bool es) {
    lang_ = es ? "es" : "en";
    settings_.Set("idioma", lang_);
    SetLanguage(es);
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetPaletteColor(int i, uint32_t argb) {
    if (i < 0 || i >= 6) return;
    palette_[i] = 0xFF000000 | argb;
    SaveSettings();
    UpdateCursor();  // el cursor lleva el color
    if (bar_) bar_->Refresh();
}

void App::ResetPalette() {
    for (int i = 0; i < 6; ++i) palette_[i] = kPalette[i];
    SaveSettings();
    UpdateCursor();
    if (bar_) bar_->Refresh();
}

void App::SetInkTimes(double wait, double fade) {
    wait = std::clamp(wait, 0.5, 60.0);
    fade = std::clamp(fade, 0.0, 5.0);
    ink_.Configure(wait, fade);
    settings_.SetDouble("tinta_segundos", std::round(wait * 10) / 10);
    settings_.SetDouble("tinta_fundido", std::round(fade * 10) / 10);
    SaveSettings();
}

void App::SetCountdownMinutes(int m) {
    countdownCustom_ = std::clamp(m, 1, 180);
    settings_.SetInt("cuenta_atras_minutos", countdownCustom_);
    SaveSettings();
    if (bar_) bar_->Refresh();
}

namespace {
// Carácter que escribe la combinación Ctrl+Alt (= AltGr en el teclado español) con esa tecla; 0 si ninguno.
wchar_t AltGrChar(UINT vk) {
    BYTE ks[256] = {};
    ks[VK_CONTROL] = ks[VK_MENU] = ks[VK_LCONTROL] = ks[VK_RMENU] = 0x80;
    HKL hkl = GetKeyboardLayout(0);
    wchar_t buf[8] = {};
    // Flag 4: no cambia el estado del teclado (las teclas muertas no se quedan esperando).
    int n = ToUnicodeEx(vk, MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, hkl), ks, buf, 8, 4, hkl);
    return n != 0 && buf[0] >= 32 ? buf[0] : 0;
}
}  // namespace

HotkeyChange App::SetHotkey(HotkeyId id, const core::HotkeySpec& h, std::wstring* other) {
    int i = (int)id;
    core::HotkeySpec check;
    if (i < 1 || i >= (int)HotkeyId::Count || !(h.ctrl || h.alt || h.win) || !core::ParseHotkey(core::FormatHotkey(h), &check))
        return HotkeyChange::Invalid;
    if (h.alt && !h.ctrl && !h.win && h.key == "F4") return HotkeyChange::Invalid;  // cerrar ventanas es de Windows
    std::string text = core::FormatHotkey(h);
    for (int j = 1; j < (int)HotkeyId::Count; ++j)
        if (j != i && core::FormatHotkey(hotkeys_[j]) == text) {
            if (other) *other = Tx((S)((int)S::SetKeyDraw + j - 1));
            return HotkeyChange::Duplicate;
        }
    UINT vk = VirtualKey(h.key);
    if (h.ctrl && h.alt && !h.win) {
        if (wchar_t ch = AltGrChar(vk)) {
            if (other) *other = std::wstring(1, ch);
            return HotkeyChange::Types;
        }
    }
    UnregisterHotKey(hwnd_, i);
    UINT mods = MOD_NOREPEAT | (h.ctrl ? MOD_CONTROL : 0) | (h.alt ? MOD_ALT : 0) | (h.shift ? MOD_SHIFT : 0) |
                (h.win ? MOD_WIN : 0);
    if (!RegisterHotKey(hwnd_, i, mods, vk)) {
        Log("Atajo nuevo para %s ocupado (%lu)", kHotkeyKey[i], GetLastError());
        if (hotkeyOk_[i] && !hotkeysSuspended_) RegisterHotkeys(false);  // el anterior sigue
        return HotkeyChange::Busy;
    }
    if (hotkeysSuspended_) UnregisterHotKey(hwnd_, i);  // se registran todos al acabar la captura
    hotkeys_[i] = h;
    hotkeyOk_[i] = true;
    settings_.Set(kHotkeyKey[i], text);
    SaveSettings();
    if (bar_) bar_->Refresh();
    return HotkeyChange::Ok;
}

void App::SuspendHotkeys(bool on) {
    if (on == hotkeysSuspended_) return;
    hotkeysSuspended_ = on;
    if (on) {
        for (int i = 1; i < (int)HotkeyId::Count; ++i) UnregisterHotKey(hwnd_, i);
    } else {
        RegisterHotkeys(false);
    }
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
    case HotkeyId::Focus:
        SetFocus(!focusOn_);
        break;
    case HotkeyId::Hide:
        SetHidden(!hidden_);
        break;
    case HotkeyId::Clear:
        ClearAll();
        break;
    case HotkeyId::Zoom:
        ToggleZoom();
        break;
    case HotkeyId::Board:
        ToggleBoard();
        break;
    case HotkeyId::Notes:
        ToggleNotes();
        break;
    case HotkeyId::Laser:
        SetPointer(!pointerOn_);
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
    if (drag_ != Drag::None) leaveAfterStroke_ = true;
    else LeaveDraw();
}

// ---------------------------------------------------------------- monitores y lienzos

void App::RefreshMonitors() {
    struct Found {
        HMONITOR h;
        std::wstring device;
        RECT rect;
    };
    if (lz_.on) StopLiveZoom(false);  // cambia la geometría de los monitores: fuera la ampliación
    if (space_ != Space::Screen) {  // cambia la geometría de los monitores: fuera el espacio
        spaceLeavesDraw_ = false;
        ExitSpace(false);
    }
    StopTimer(hwnd_, kTimerAnim);
    dropSurface_ = -1;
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
        drag_ = Drag::None;
        dragCanvas_ = nullptr;
    }
    if (editing_ && !CanvasFor(text_.surface)) editing_ = false;
    selected_.clear();
    ClearLaserTrail();
    if (focusOn_) {
        focusSurface_ = -1;
        FollowFocus();
    }
    for (Monitor& m : monitors_)
        if (scene_.HasStrokes(m.surface)) EnsureCanvas(m);
    if (clockSurface_ >= 0) {
        if (Monitor* cm = MonitorFor(clockSurface_); cm && EnsureCanvas(*cm)) {
            clockShown_ = -1;
            clockDrawn_ = {};
            RenderClock();
        } else {
            StopCountdown();
        }
    }
    if (bar_ && bar_->Exists()) bar_->PlaceOnMonitor(MonitorFromWindow(bar_->Hwnd(), MONITOR_DEFAULTTONEAREST));
    if (mirror_) mirror_->Rebind();  // los lienzos se han rehecho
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

Canvas* App::CanvasFor(int surface) {
    Monitor* m = MonitorFor(surface);
    return m ? m->canvas.get() : nullptr;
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
    SyncZOrderHook();
    return m.canvas.get();
}

void App::ReleaseIdleCanvases() {
    // Sin anotaciones y en modo ratón, el lienzo se destruye y libera sus texturas.
    for (Monitor& m : monitors_)
        if (m.canvas && m.surface != drawSurface_ && !scene_.HasStrokes(m.surface) && m.surface != spaceSurface_ &&
            m.surface != dropSurface_ && m.surface != clockSurface_ &&
            !(focusOn_ && m.surface == focusSurface_) && m.canvas.get() != laserCanvas_ &&
            !(editing_ && m.canvas.get() == textCanvas_) && !(mirror_ && m.surface == mirror_->Surface()) &&
            !(clicksOn_ && m.surface == ringSurface_) && !(haloOn_ && m.surface == haloSurface_) &&
            !(keysOn_ && m.surface == keysSurface_)) {
            m.canvas->Destroy();
            m.canvas.reset();
        }
    SyncZOrderHook();
}

void App::SyncZOrderHook() {
    bool want = CanvasCount() > 0;
    if (want == (zHooks_[0] != nullptr)) return;
    if (want) {
        // Fuera de contexto y sin los eventos de este proceso (los que provoca el propio Raise no vuelven aquí).
        const DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
        const DWORD events[3] = {EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_SHOW, EVENT_OBJECT_REORDER};
        for (int i = 0; i < 3; ++i) zHooks_[i] = SetWinEventHook(events[i], events[i], nullptr, OnZOrderEvent, 0, 0, flags);
        if (!zHooks_[0]) Log("SetWinEventHook(primer plano) falló: %lu", GetLastError());
    } else {
        for (HWINEVENTHOOK& h : zHooks_)
            if (h) {
                UnhookWinEvent(h);
                h = nullptr;
            }
    }
}

void CALLBACK App::OnZOrderEvent(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD, DWORD) {
    if (ev != EVENT_OBJECT_REORDER && (obj != OBJID_WINDOW || child != CHILDID_SELF || !h || GetAncestor(h, GA_ROOT) != h))
        return;  // de las ventanas que se muestran, solo las de primer nivel
    if (g_app.zPending_) return;  // una comprobación por ráfaga
    g_app.zPending_ = true;
    PostMessageW(g_app.hwnd_, WM_APP_ZORDER, 0, 0);
}

void App::KeepOnTop() {
    zPending_ = false;
    for (Monitor& m : monitors_) {
        if (!m.canvas) continue;
        // ¿Hay por encima del lienzo una ventana visible «siempre encima» de otro programa, en su monitor?
        for (HWND w = GetTopWindow(nullptr); w && w != m.canvas->Hwnd(); w = GetWindow(w, GW_HWNDNEXT)) {
            if (!IsWindowVisible(w) || IsOurWindow(w) || !(GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST)) continue;
            BOOL cloaked = FALSE;
            DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            RECT r, x;
            if (cloaked || !GetWindowRect(w, &r) || !IntersectRect(&x, &r, &m.rect)) continue;
            RaiseAll();
            return;
        }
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
    FollowHalo();  // en modo dibujo no hay halo
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
    Log("Modo dibujo en el monitor %d", m->surface);
}

void App::LeaveDraw() {
    if (!Drawing()) return;
    if (lz_.on) StopLiveZoom(false, false);  // el zoom en vivo solo existe en modo dibujo
    if (space_ != Space::Screen) {  // el zoom, congelar y la pizarra solo existen en modo dibujo
        spaceLeavesDraw_ = false;
        ExitSpace(true);
    }
    if (drag_ != Drag::None && dragCanvas_) PointerUp(dragCanvas_);
    leaveAfterStroke_ = false;
    if (editing_) FinishText();
    if (radial_) radial_->Close();
    radialGesture_ = false;
    cropArmed_ = false;
    ClearSelection();
    ClearLaserTrail();
    if (polling_) {
        StopTimer(hwnd_, kTimerPoll);
        polling_ = false;
    }
    Monitor* m = MonitorFor(drawSurface_);
    drawSurface_ = -1;
    if (m && m->canvas) m->canvas->SetDrawMode(false);
    if (prevForeground_ && IsWindow(prevForeground_)) SetForegroundWindow(prevForeground_);
    prevForeground_ = nullptr;
    FollowHalo();
    ReleaseIdleCanvases();
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
    Log("Modo ratón");
}

void App::SetHidden(bool on) {
    if (on && Drawing()) LeaveDraw();
    hidden_ = on;
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->SetAnnotationsHidden(on);
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
}

// ---------------------------------------------------------------- ajustes de la barra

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

void App::Notify(const std::wstring& text, UINT ms) {
    if (bar_) bar_->Notify(text, ms);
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
    if (selftest_) return testAutostart_;
    wchar_t v[MAX_PATH * 2];
    DWORD size = sizeof v;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"Pizarra", RRF_RT_REG_SZ, nullptr, v, &size) == ERROR_SUCCESS;
}

void App::SetAutostart(bool on) {
    if (selftest_) {
        testAutostart_ = on;
        return;
    }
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
    case IdSettings: OpenSettings(); break;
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
        case kTimerSmart: OnSmartTimer(); break;
        case kTimerLaser:
            StopTimer(hwnd_, kTimerLaser);
            RenderLaser();
            break;
        case kTimerFocus:
            StopTimer(hwnd_, kTimerFocus);
            FollowFocus();
            break;
        case kTimerView:
            StopTimer(hwnd_, kTimerView);
            RenderSpace();
            break;
        case kTimerAnim: OnAnimTimer(); break;
        case kTimerLive: OnLiveTimer(); break;
        case kTimerClock: OnClockTimer(); break;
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
    case WM_APP_LASER:
        RenderLaser();
        return 0;
    case WM_APP_FOCUS:
        FollowFocus();
        return 0;
    case WM_APP_CLOSED:
        if (w == 1) NotesClosed();
        else if (w == 2) ViewerClosed();
        else if (w == 3) MirrorClosed();
        else if (w == 4) SettingsClosed();
        return 0;
    case WM_INPUT:
        // Movimiento del ratón mientras el foco o el láser están puestos: se agrupa en un pintado por fotograma.
        if (focusOn_ && !focusPending_) {
            focusPending_ = true;
            PostMessageW(hwnd_, WM_APP_FOCUS, 0, 0);
        }
        if (pointerOn_) FollowPointer();
        OnRawInput((HRAWINPUT)l);
        break;
    case WM_APP_HALO:
        FollowHalo();
        return 0;
    case WM_APP_ZORDER:
        KeepOnTop();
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
    case WM_RENDERFORMAT:
    case WM_RENDERALLFORMATS:
    case WM_DESTROYCLIPBOARD:
        ClipboardMessage(m);
        return 0;
    case WM_CLOSE:
        // taskkill (sin /F) o cualquiera que pida cerrar: como «Salir», recogiendo todo. Sin esto, la ventana
        // principal se destruía y el proceso seguía vivo sin bandeja ni atajos.
        Log("Se pide cerrar (WM_CLOSE)");
        Quit();
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (w) {
            if (notes_) notes_->Close();  // guarda las notas
            SaveSettings();
        }
        return 0;
    }
    return DefWindowProcW(hwnd_, m, w, l);
}

// ---------------------------------------------------------------- posición de las notas

bool App::NotesRect(RECT* r) const {
    std::string v = settings_.Get("notas_ventana");
    int x, y, w, h;
    if (std::sscanf(v.c_str(), "%d,%d,%d,%d", &x, &y, &w, &h) != 4 || w < 120 || h < 80) return false;
    RECT cand = {x, y, x + w, y + h};
    // Solo si sigue dentro de algún monitor.
    if (!MonitorFromRect(&cand, MONITOR_DEFAULTTONULL)) return false;
    *r = cand;
    return true;
}

void App::SetNotesRect(const RECT& r) {
    char b[64];
    std::snprintf(b, sizeof b, "%ld,%ld,%ld,%ld", r.left, r.top, r.right - r.left, r.bottom - r.top);
    settings_.Set("notas_ventana", b);
    SaveSettings();
}
