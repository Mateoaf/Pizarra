#include "app/selftest.h"
#include "app/settingswin.h"
#include "app/text.h"

#include "app/common.h"

#include <dwmapi.h>
#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>

#include "app/app.h"
#include "app/bar.h"
#include "app/canvas.h"
#include "app/capture.h"
#include "app/gfx.h"
#include "app/mirror.h"
#include "core/pressure.h"
#include "app/notes.h"
#include "app/radial.h"
#include "app/render.h"
#include "app/viewer.h"

using core::Box;
using core::Pt;

namespace {

std::string g_out;
int g_fail = 0, g_pass = 0;

void Line(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_out += b;
    g_out += "\n";
    Log("prueba: %s", b);
}

void Check(bool ok, const char* what, const char* detailFmt = "", ...) {
    char d[512] = "";
    va_list a;
    va_start(a, detailFmt);
    vsnprintf(d, sizeof d, detailFmt, a);
    va_end(a);
    (ok ? g_pass : g_fail)++;
    Line("[%s] %s%s%s", ok ? "OK" : "FALLO", what, *d ? "  -- " : "", d);
}

void Pump(DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) continue;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        g_app.CheckRecover();
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(end - now), QS_ALLINPUT);
    }
}

void PumpNow() { Pump(0); }

int R(uint32_t p) { return (p >> 16) & 255; }
int G(uint32_t p) { return (p >> 8) & 255; }
int B(uint32_t p) { return p & 255; }
bool Near(uint32_t p, uint32_t want, int tol) {
    return std::abs(R(p) - R(want)) <= tol && std::abs(G(p) - G(want)) <= tol && std::abs(B(p) - B(want)) <= tol;
}
char* Hex(uint32_t p) {
    static char b[4][16];
    static int i;
    i = (i + 1) % 4;
    snprintf(b[i], 16, "%02X%02X%02X", R(p), G(p), B(p));
    return b[i];
}

// Fondo uniforme y conocido bajo el lienzo, para que los píxeles no dependan del escritorio.
constexpr uint32_t kGray = 0xFFC8C8C8;
LRESULT CALLBACK BackProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

HWND MakeBackground(RECT r) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = BackProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = CreateSolidBrush(RGB(0xC8, 0xC8, 0xC8));
    wc.lpszClassName = L"PizarraPruebaFondo";
    wc.hCursor = TestCursor();
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, r.left,
                             r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    return h;
}

std::vector<Pt> Seg(Pt a, Pt b, float step = 4) {
    std::vector<Pt> v;
    float d = core::Dist(a, b);
    int n = std::max(1, (int)(d / step));
    for (int i = 0; i <= n; ++i) v.push_back(a + (b - a) * ((float)i / n));
    return v;
}

core::Stroke MakeStroke(core::Tool t, std::vector<Pt> pts, float width, float border, uint32_t color = 0xFFFFD60A) {
    core::Stroke s;
    s.tool = t;
    s.pts = std::move(pts);
    s.width = width;
    s.border = border;
    s.color = color;
    return s;
}

double CpuMs() {
    FILETIME c, e, k, u;
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    auto v = [](FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000.0; };
    return v(k) + v(u);
}

// Contenido «secreto» que la censura debe tapar: tablero blanco y negro con texto rojo.
LRESULT CALLBACK SecretProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH), white = (HBRUSH)GetStockObject(WHITE_BRUSH);
        for (int y = 0; y < r.bottom; y += 8)
            for (int x = 0; x < r.right; x += 8) {
                RECT c = {x, y, x + 8, y + 8};
                FillRect(dc, &c, ((x + y) / 8) % 2 ? black : white);
            }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(230, 20, 20));
        HFONT f = CreateFontW(40, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
        HGDIOBJ old = SelectObject(dc, f);
        DrawTextW(dc, L"clave 1234", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old);
        DeleteObject(f);
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND MakeSecret(RECT r) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = SecretProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PizarraPruebaSecreto";
    wc.hCursor = TestCursor();
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, r.left,
                             r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    return h;
}

// Ventana de origen para el espejo: barras de colores (ni blanco, ni negro, ni rojo) y un secreto en (350,50)-(550,170).
constexpr uint32_t kBars[4] = {0xFF3060D0, 0xFF30B050, 0xFFE08020, 0xFF9040C0};
LRESULT CALLBACK SourceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        for (int x = 0, i = 0; x < r.right; x += 40, ++i) {
            uint32_t c = kBars[i % 4];
            HBRUSH b = CreateSolidBrush(RGB((c >> 16) & 255, (c >> 8) & 255, c & 255));
            RECT bar = {x, 0, x + 40, r.bottom};
            FillRect(dc, &bar, b);
            DeleteObject(b);
        }
        HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH), white = (HBRUSH)GetStockObject(WHITE_BRUSH);
        for (int y = 50; y < 170; y += 8)
            for (int x = 350; x < 550; x += 8) {
                RECT c = {x, y, x + 8, y + 8};
                FillRect(dc, &c, ((x + y) / 8) % 2 ? black : white);
            }
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

HWND MakeSource(RECT r) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = SourceProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PizarraPruebaOrigen";
    wc.hCursor = TestCursor();
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, r.left, r.top, r.right - r.left,
                             r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(h, SW_SHOWNOACTIVATE);
    UpdateWindow(h);
    return h;
}

// Mueve el ratón de verdad (genera la entrada que siguen el foco y el láser). Sin clics.
void MoveMouse(POINT p) {
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)std::lround((p.x - vx + 0.5) * 65535.0 / vw);
    in.mi.dy = (LONG)std::lround((p.y - vy + 0.5) * 65535.0 / vh);
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &in, sizeof in);
}

// Lee la imagen del portapapeles (CF_DIB de 32 bits, de abajo arriba).
bool ClipboardImage(int* w, int* h, std::vector<uint32_t>* px) {
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    if (HANDLE hd = GetClipboardData(CF_DIB)) {
        if (auto* bi = (BITMAPINFOHEADER*)GlobalLock(hd)) {
            if (bi->biBitCount == 32 || bi->biBitCount == 24) {
                *w = bi->biWidth;
                *h = std::abs(bi->biHeight);
                px->resize((size_t)*w * *h);
                int bpp = bi->biBitCount / 8;
                size_t stride = ((size_t)*w * bpp + 3) & ~(size_t)3;
                auto* src = (BYTE*)bi + bi->biSize;
                for (int y = 0; y < *h; ++y) {
                    BYTE* row = src + (size_t)(bi->biHeight > 0 ? *h - 1 - y : y) * stride;
                    for (int x = 0; x < *w; ++x)
                        (*px)[(size_t)y * *w + x] = 0xFF000000 | row[x * bpp] | row[x * bpp + 1] << 8 | row[x * bpp + 2] << 16;
                }
                ok = true;
            }
            GlobalUnlock(hd);
        }
    }
    CloseClipboard();
    return ok;
}

bool ClipboardHasPng() {
    if (!OpenClipboard(nullptr)) return false;
    bool ok = IsClipboardFormatAvailable(RegisterClipboardFormatW(L"PNG"));
    CloseClipboard();
    return ok;
}

// Guarda y repone el texto del portapapeles del usuario (la prueba de copiar lo pisa).
std::wstring SaveClipboardText(bool* had) {
    std::wstring t;
    *had = false;
    if (!OpenClipboard(nullptr)) return t;
    if (HANDLE hd = GetClipboardData(CF_UNICODETEXT))
        if (auto* p = (const wchar_t*)GlobalLock(hd)) {
            t = p;
            *had = true;
            GlobalUnlock(hd);
        }
    CloseClipboard();
    return t;
}

void RestoreClipboardText(bool had, const std::wstring& t) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    if (had) {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * 2);
        if (g) {
            memcpy(GlobalLock(g), t.c_str(), (t.size() + 1) * 2);
            GlobalUnlock(g);
            if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
        }
    }
    CloseClipboard();
}

}  // namespace

int RunSelfTest(const std::wstring& reportPath) {
    Line("Pruebas de integración de Pizarra");
    // Algunas pruebas mueven el ratón de verdad: se espera a que nadie toque el equipo (como entrada_real.ps1).
    for (ULONGLONG t0 = GetTickCount64();;) {
        LASTINPUTINFO li{sizeof li};
        GetLastInputInfo(&li);
        if (GetTickCount() - li.dwTime >= 5000) break;
        if (GetTickCount64() - t0 > 5 * 60 * 1000) {
            Line("Sin 5 s de reposo del usuario en 5 min: no se prueba");
            return 2;
        }
        Pump(250);
    }
    HMONITOR hmon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const App::Monitor* mon = nullptr;
    for (const App::Monitor& m : g_app.Monitors())
        if (m.handle == hmon) mon = &m;
    if (!mon) {
        Line("No se encuentra el monitor principal");
        return 1;
    }
    const int surface = mon->surface;
    const RECT mr = mon->rect;
    const int mw = mr.right - mr.left, mh = mr.bottom - mr.top;
    Line("Monitor principal: %dx%d; gráfica del lienzo: %s", mw, mh, ToUtf8(g_gfx.adapterName).c_str());

    // Memoria al arrancar, antes de que la prueba cree su propio dispositivo de captura (que el controlador
    // no devuelve del todo). La del reposo tras usarla la mide tests\entrada_real.ps1 sobre la app real.
    Pump(300);
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof pmc;
    K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof pmc);
    double mb = pmc.PrivateUsage / 1048576.0;
    Check(mb < 60, "Memoria privada al arrancar", "%.1f MB", mb);

    DesktopCapture cap;
    if (!cap.Init(hmon)) {
        Line("No se puede capturar el monitor con Desktop Duplication");
        return 1;
    }
    Line("Gráfica de la captura: %s", ToUtf8(cap.AdapterName()).c_str());
    auto grab = [&](DWORD ms = 350) { return cap.Grab(ms, PumpNow); };
    auto px = [&](float x, float y) { return cap.Px((int)x, (int)y); };  // coordenadas del monitor

    // Zona de pruebas en el centro del monitor.
    const float cx = mw / 2.f, cy = mh / 2.f;
    RECT zone = {(LONG)(cx - 600), (LONG)(cy - 350), (LONG)(cx + 600), (LONG)(cy + 350)};
    RECT zoneScreen = zone;
    OffsetRect(&zoneScreen, mr.left, mr.top);
    HWND back = MakeBackground(zoneScreen);
    const float L = (float)zone.left, T = (float)zone.top;
    Pump(300);
    grab(500);
    Check(Near(px(cx, cy), kGray, 12), "Fondo de pruebas visible en la captura", "%s", Hex(px(cx, cy)));

    // 1. Lápiz con borde de contraste.
    float y1 = T + 80;
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({L + 60, y1}, {L + 840, y1}), 12, 4));
    grab();
    Check(Near(px(cx, y1), 0xFFFFD60A, 30), "El trazo aparece en la captura", "centro %s", Hex(px(cx, y1)));
    uint32_t edge = px(cx, y1 + 8);
    Check(R(edge) < 90 && G(edge) < 90 && B(edge) < 90, "Borde de contraste oscuro alrededor del amarillo", "%s",
          Hex(edge));
    Check(Near(px(cx, y1 + 16), kGray, 12), "Fuera del trazo se ve el fondo", "%s", Hex(px(cx, y1 + 16)));

    // 2. La barra no sale en la captura; sin la exclusión, sí (prueba de control).
    Bar* bar = g_app.GetBar();
    RECT bb = bar->Bounds();
    int bw = bb.right - bb.left, bh = bb.bottom - bb.top;
    int bx = (int)(L + std::max(0, (int)(zone.right - zone.left - bw) / 2)), by = (int)(T + 200);
    bar->SetBounds(mr.left + bx, mr.top + by, bw, bh);
    bar->Show(true);
    bar->RaiseAll();
    auto barNotGray = [&] {
        long n = 0, k = 0;
        for (int y = by + 3; y < by + bh - 3; y += 2)
            for (int x = bx + 3; x < bx + bw - 3; x += 2, ++n) k += !Near(cap.Px(x, y), kGray, 12);
        return n ? 100.0 * k / n : 0.0;
    };
    grab();
    double excluded = barNotGray();
    if (excluded >= 1) {  // diagnóstico: dónde están los píxeles distintos
        int x0 = 99999, y0 = 99999, x1 = -1, y1b = -1;
        uint32_t sample = 0;
        for (int y = by; y < by + bh; ++y)
            for (int x = bx; x < bx + bw; ++x)
                if (!Near(cap.Px(x, y), kGray, 12)) {
                    x0 = std::min(x0, x - bx), y0 = std::min(y0, y - by), x1 = std::max(x1, x - bx), y1b = std::max(y1b, y - by);
                    sample = cap.Px(x, y);
                }
        Line("  distintos en x %d..%d, y %d..%d de %dx%d (ej. %s)", x0, x1, y0, y1b, bw, bh, Hex(sample));
    }
    SetWindowDisplayAffinity(bar->Hwnd(), WDA_NONE);
    grab();
    double control = barNotGray();
    SetWindowDisplayAffinity(bar->Hwnd(), WDA_EXCLUDEFROMCAPTURE);
    Check(excluded < 1, "La barra no aparece en la captura", "%.1f %% de píxeles distintos del fondo", excluded);
    Check(control > 50, "Control: sin la exclusión, la barra sí aparece", "%.1f %%", control);
    DWORD aff = 0;
    GetWindowDisplayAffinity(bar->Hwnd(), &aff);
    Check(aff == WDA_EXCLUDEFROMCAPTURE, "La barra vuelve a quedar excluida");
    bar->PlaceOnMonitor(hmon);

    // 3. Subrayador: translúcido y sin oscurecerse donde se cruza consigo mismo.
    Pt h0 = {L + 520, T + 160};
    std::vector<Pt> hp = Seg(h0, h0 + Pt{200, 200});
    for (Pt p : Seg(h0 + Pt{200, 200}, h0 + Pt{200, 0})) hp.push_back(p);
    for (Pt p : Seg(h0 + Pt{200, 0}, h0 + Pt{0, 200})) hp.push_back(p);
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Highlighter, hp, 30, 0));
    grab();
    uint32_t once = px(h0.x + 40, h0.y + 40), cross = px(h0.x + 100, h0.y + 100);
    Check(B(once) > 80 && B(once) < 170 && R(once) > 200, "El subrayador es translúcido", "%s", Hex(once));
    Check(Near(once, cross, 8), "El subrayador no se oscurece al cruzarse", "una pasada %s, cruce %s", Hex(once),
          Hex(cross));

    // 4. Deshacer, rehacer y borrar todo (que también se deshace).
    g_app.Undo();
    grab();
    Check(Near(px(h0.x + 40, h0.y + 40), kGray, 12), "Deshacer quita el subrayado");
    g_app.Redo();
    grab();
    Check(Near(px(h0.x + 40, h0.y + 40), once, 10), "Rehacer lo devuelve");
    g_app.ClearAll();
    grab();
    Check(Near(px(cx, y1), kGray, 12) && Near(px(h0.x + 40, h0.y + 40), kGray, 12), "Borrar todo limpia la pantalla");
    g_app.Undo();
    grab();
    Check(Near(px(cx, y1), 0xFFFFD60A, 30), "Deshacer «Borrar todo» devuelve los trazos");
    g_app.ClearAll();

    // 5. Flecha recta y rectángulo.
    Pt a0 = {L + 100, T + 420}, a1 = {L + 420, T + 420};
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Arrow, Seg(a0, a1), 10, 3, 0xFF00D8FF));
    core::Stroke rect = MakeStroke(core::Tool::Rect, {{L + 520, T + 330}, {L + 820, T + 520}}, 10, 3, 0xFF3DDC5A);
    g_app.AddStrokeForTest(surface, rect);
    grab();
    Check(Near(px(a1.x - 25, a1.y + 11), 0xFF00D8FF, 40), "La flecha tiene punta", "%s", Hex(px(a1.x - 25, a1.y + 11)));
    Check(Near(px(a0.x + 150, a0.y), 0xFF00D8FF, 40), "Cuerpo de la flecha");
    Check(Near(px(L + 520, T + 425), 0xFF3DDC5A, 40), "Lado del rectángulo", "%s", Hex(px(L + 520, T + 425)));
    Check(Near(px(L + 670, T + 425), kGray, 12), "El rectángulo está vacío por dentro");

    // 6. Modo ratón: los clics atraviesan el lienzo; modo dibujo: el lienzo los recibe.
    POINT probe = {(LONG)(mr.left + a0.x + 150), (LONG)(mr.top + a0.y)};
    HWND canvasHwnd = nullptr;
    for (const App::Monitor& m : g_app.Monitors())
        if (m.surface == surface && m.canvas) canvasHwnd = m.canvas->Hwnd();
    Check(canvasHwnd && WindowFromPoint(probe) == back, "Modo ratón: el clic llega a la ventana de debajo");
    g_app.EnterDraw(hmon);
    PumpNow();
    Check(g_app.Drawing() && WindowFromPoint(probe) == canvasHwnd, "Modo dibujo: el lienzo recibe el clic");
    g_app.LeaveDraw();
    PumpNow();
    Check(!g_app.Drawing() && WindowFromPoint(probe) == back, "Al volver al ratón, los clics atraviesan otra vez");
    LONG_PTR ex = canvasHwnd ? GetWindowLongPtrW(canvasHwnd, GWL_EXSTYLE) : 0;
    Check((ex & WS_EX_TOPMOST) && (ex & WS_EX_TOOLWINDOW) && (ex & WS_EX_NOREDIRECTIONBITMAP) && (ex & WS_EX_TRANSPARENT) &&
              (ex & WS_EX_LAYERED),
          "Estilos del lienzo en modo ratón");
    Check(canvasHwnd && GetPropW(canvasHwnd, L"NonRudeHWND"), "El lienzo no cuenta como pantalla completa (NonRudeHWND)");

    // 7. Ocultar y mostrar.
    g_app.SetHidden(true);
    grab();
    Check(Near(px(L + 520, T + 425), kGray, 12), "Ocultar anotaciones");
    g_app.SetHidden(false);
    grab();
    Check(Near(px(L + 520, T + 425), 0xFF3DDC5A, 40), "Mostrar anotaciones");

    // 8. Recuperación tras perder el dispositivo gráfico (se fuerza la reconstrucción).
    g_deviceLost = true;
    Pump(100);
    grab(500);
    Check(Near(px(L + 520, T + 425), 0xFF3DDC5A, 40) && !g_deviceLost, "Se reconstruye tras perder el dispositivo",
          "%s", Hex(px(L + 520, T + 425)));
    g_app.ClearAll();
    Pump(100);
    Check(g_app.CanvasCount() == 0, "Sin anotaciones y en modo ratón no queda lienzo", "%d lienzos", g_app.CanvasCount());

    // 9. Tinta temporal: se desvanece sola y sale del historial, sin repintar durante el fundido.
    g_app.SetFadeTimes(0.6, 0.4);
    core::Stroke tmp = MakeStroke(core::Tool::Pen, Seg({L + 60, T + 300}, {L + 400, T + 300}), 12, 4);
    tmp.temporal = true;
    g_app.AddStrokeForTest(surface, tmp);
    grab(150);
    Check(Near(px(L + 200, T + 300), 0xFFFFD60A, 30), "La tinta temporal aparece");
    long drawsBefore = g_counters.draws;
    ULONGLONG t0 = GetTickCount64();
    while (g_app.InkActive() && GetTickCount64() - t0 < 4000) Pump(20);
    double took = (GetTickCount64() - t0) / 1000.0;
    grab();
    Check(!g_app.InkActive() && took > 0.6 && took < 2.0, "Se desvanece a su tiempo", "%.2f s", took);
    Check(Near(px(L + 200, T + 300), kGray, 12), "Tras desvanecerse ya no se ve", "%s", Hex(px(L + 200, T + 300)));
    Check(!g_app.Scene().HasTemporal() && g_app.Scene().Strokes().empty(), "La tinta temporal sale del documento");
    Check(g_counters.draws == drawsBefore, "Fundido sin repintar el lienzo", "%ld pintados", g_counters.draws - drawsBefore);
    Pump(100);
    Check(g_app.CanvasCount() == 0, "Al desvanecerse, se libera el lienzo");
    g_app.Undo();  // lo último en el historial es el «Borrar todo» de antes, no la tinta temporal
    grab();
    Check(!g_app.Scene().HasTemporal() && Near(px(L + 520, T + 425), 0xFF3DDC5A, 40),
          "Deshacer no resucita la tinta temporal: devuelve lo borrado antes");
    g_app.ClearAll();


    // ================================================================ Fase 2
    Canvas* cv = nullptr;
    auto canvas = [&]() -> Canvas* {
        for (const App::Monitor& m : g_app.Monitors())
            if (m.surface == surface) return m.canvas.get();
        return nullptr;
    };
    auto drag = [&](std::vector<Pt> pts) {
        cv = canvas();
        if (!cv) return;
        g_app.PointerDown(cv, pts[0]);
        for (size_t i = 1; i < pts.size(); ++i) {
            g_app.PointerMove(cv, {pts[i]});
            PumpNow();
        }
        g_app.PointerUp(cv);
        PumpNow();
    };
    auto countNear = [&](Box b, uint32_t color, int tol) {
        int n = 0;
        for (int y = (int)b.t; y < (int)b.b; ++y)
            for (int x = (int)b.l; x < (int)b.r; ++x) n += Near(cap.Px(x, y), color, tol);
        return n;
    };
    auto notGray = [&](RECT r) {  // % de píxeles distintos del fondo en un rectángulo del monitor
        long n = 0, k = 0;
        for (int y = r.top + 2; y < r.bottom - 2; y += 2)
            for (int x = r.left + 2; x < r.right - 2; x += 2, ++n) k += !Near(cap.Px(x, y), kGray, 12);
        return n ? 100.0 * k / n : 0.0;
    };
    auto toMon = [&](RECT r) {
        OffsetRect(&r, -mr.left, -mr.top);
        return r;
    };
    g_app.SetFadeTimes(2.5, 0.5);

    // 11. Censura: tapa por completo un contenido con detalle, fotograma a fotograma, pase lo que pase.
    RECT secretMon = {(LONG)L + 60, (LONG)T + 40, (LONG)L + 360, (LONG)T + 160};
    RECT secretScr = secretMon;
    OffsetRect(&secretScr, mr.left, mr.top);
    HWND secret = MakeSecret(secretScr);
    Pump(200);
    grab();
    int blackSeen = countNear({(float)secretMon.left, (float)secretMon.top, (float)secretMon.right, (float)secretMon.bottom},
                              0xFF000000, 20);
    int redSeen = countNear({(float)secretMon.left, (float)secretMon.top, (float)secretMon.right, (float)secretMon.bottom},
                            0xFFE61414, 40);
    Check(blackSeen > 1000 && redSeen > 50, "Control: el contenido secreto se ve sin censura", "%d negros, %d rojos",
          blackSeen, redSeen);
    core::Stroke cen = MakeStroke(core::Tool::Censor, {{(float)secretMon.left - 10, (float)secretMon.top - 10},
                                                       {(float)secretMon.right + 10, (float)secretMon.bottom + 10}},
                                  0, 0, 0xFF000000);
    cen.temporal = true;  // la censura no admite tinta temporal: el núcleo la fija
    uint32_t cenId = g_app.AddStrokeForTest(surface, cen);
    long frames = 0, badFrames = 0, worst = 0;
    bool stripes = false;
    auto censorFrame = [&] {
        // Cada píxel del secreto (y su margen) debe ser del gris de la censura o de su raya.
        long bad = 0;
        bool sawBase = false, sawStripe = false;
        for (int y = secretMon.top - 8; y < secretMon.bottom + 8; ++y)
            for (int x = secretMon.left - 8; x < secretMon.right + 8; ++x) {
                uint32_t p = cap.Px(x, y);
                bool base = Near(p, kCensorBase, 4), stripe = Near(p, kCensorStripe, 4);
                sawBase |= base;
                sawStripe |= stripe;
                bad += !base && !stripe;
            }
        ++frames;
        if (bad) ++badFrames;
        worst = std::max(worst, bad);
        stripes |= sawBase && sawStripe;
    };
    auto watch = [&](DWORD ms, const std::function<void()>& action) {
        bool done = false;
        cap.Grab(ms, [&] {
            if (!done) {
                done = true;
                action();
            }
            PumpNow();
        }, censorFrame);
    };
    grab();
    censorFrame();
    Check(badFrames == 0, "La censura tapa el contenido por completo", "%ld píxeles sin tapar", worst);
    Check(stripes, "La censura es gris oscuro con rayas diagonales");
    const core::Stroke* cs = g_app.Scene().Find(cenId);
    Check(cs && !cs->temporal, "La censura nunca es tinta temporal");
    frames = badFrames = worst = 0;
    // Un trazo normal al lado, para ver que lo demás sí se oculta y se borra.
    Pt pen0 = {L + 420, T + 100};
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg(pen0, pen0 + Pt{200, 0}), 12, 4));
    watch(400, [&] { g_app.SetHidden(true); });
    bool penHidden = Near(px(pen0.x + 100, pen0.y), kGray, 12);
    watch(300, [&] { g_app.SetHidden(false); });
    Check(penHidden && badFrames == 0, "«Ocultar anotaciones» no quita la censura", "%ld fotogramas, %ld con fugas",
          frames, badFrames);
    // Tinta temporal encima de la censura: se desvanece y la censura sigue igual.
    g_app.SetFadeTimes(0.3, 0.4);
    core::Stroke over = MakeStroke(core::Tool::Pen, Seg({(float)secretMon.left - 40, (float)secretMon.bottom + 40},
                                                        {(float)secretMon.right + 40, (float)secretMon.bottom + 40}),
                                   10, 3);
    over.temporal = true;
    long before = badFrames;
    watch(1400, [&] { g_app.AddStrokeForTest(surface, over); });
    Check(badFrames == before && !g_app.InkActive(), "La tinta temporal se va y la censura se queda",
          "%ld fotogramas vigilados", frames);
    g_app.SetFadeTimes(2.5, 0.5);
    // El borrador pasa por encima sin quitarla.
    g_app.EnterDraw(hmon);
    PumpNow();
    g_app.SetTool(core::Tool::Eraser, false);
    drag(Seg({(float)secretMon.left, (float)secretMon.top + 60}, {(float)secretMon.right, (float)secretMon.top + 60}, 6));
    Check(g_app.Scene().Find(cenId) != nullptr, "El borrador no quita la censura");
    g_app.LeaveDraw();
    PumpNow();
    // «Borrar todo» quita lo demás, mantiene la censura y pregunta con un aviso privado.
    bar = g_app.GetBar();  // la reconstrucción de los gráficos de la prueba 8 rehízo la barra
    RECT bb2 = bar->Bounds();
    int bw2 = bb2.right - bb2.left, bh2 = bb2.bottom - bb2.top;
    int bx2 = (int)(L + std::max(0, (int)(zone.right - zone.left - bw2) / 2)), by2 = (int)(T + 330);
    bar->SetBounds(mr.left + bx2, mr.top + by2, bw2, bh2);
    watch(400, [&] { g_app.ClearAll(); });
    Check(g_app.Scene().Find(cenId) && Near(px(pen0.x + 100, pen0.y), kGray, 12) && g_app.CensorPromptVisible(),
          "«Borrar todo» deja la censura y pregunta");
    RECT askR = toMon(bar->confirm.Bounds());
    double askExcluded = notGray(askR);
    SetWindowDisplayAffinity(bar->confirm.Hwnd(), WDA_NONE);
    grab();
    double askControl = notGray(askR);
    SetWindowDisplayAffinity(bar->confirm.Hwnd(), WDA_EXCLUDEFROMCAPTURE);
    Check(askExcluded < 1, "La pregunta no aparece en la captura", "%.1f %%", askExcluded);
    Check(askControl > 50, "Control: sin la exclusión, la pregunta sí aparece", "%.1f %%", askControl);
    watch(300, [&] {
        bar->confirm.Close();
        g_app.ConfirmClearCensors(false);
    });
    watch(300, [&] { g_app.Undo(); });  // vuelve el trazo
    watch(300, [&] { g_app.Redo(); });
    Check(badFrames == 0 && g_app.Scene().Find(cenId), "«Mantener», deshacer y rehacer: la censura sigue tapando",
          "%ld fotogramas", frames);
    // Pérdida del dispositivo: se reconstruye y vuelve a tapar.
    long beforeRebuild = badFrames, framesBefore = frames;
    watch(800, [&] { g_deviceLost = true; });
    bar = g_app.GetBar();
    grab();
    long leak = badFrames - beforeRebuild;
    censorFrame();
    Check(badFrames - beforeRebuild == leak, "Tras reconstruir los gráficos, la censura tapa otra vez");
    Check(leak == 0, "Mientras se reconstruyen, la censura no deja ver nada", "%ld de %ld fotogramas sin tapar", leak,
          frames - framesBefore);
    // Confirmar quita también la censura; deshacer la devuelve de una vez.
    g_app.ClearAll();
    Pump(50);
    g_app.ConfirmClearCensors(true);
    bar->confirm.Close();
    grab();
    int redAfter = countNear({(float)secretMon.left, (float)secretMon.top, (float)secretMon.right, (float)secretMon.bottom},
                             0xFFE61414, 40);
    Check(!g_app.Scene().HasStrokes(surface) && redAfter > 50, "«Quitar también» quita la censura");
    frames = badFrames = 0;
    watch(300, [&] { g_app.Undo(); });
    grab();
    censorFrame();
    Check(g_app.Scene().Find(cenId) && badFrames <= 1, "Deshacer devuelve la censura", "%ld fotogramas", frames);
    g_app.ClearAll();
    g_app.ConfirmClearCensors(true);
    bar->confirm.Close();
    DestroyWindow(secret);
    bar->PlaceOnMonitor(hmon);
    Pump(100);

    // 12. Herramientas sobre el lienzo, con la misma entrada que el ratón (en modo dibujo).
    g_app.EnterDraw(hmon);
    PumpNow();
    g_app.SetColor(1, false);  // cian
    const uint32_t cyan = kPalette[1];
    // Elipse: borde de color, centro vacío.
    g_app.SetTool(core::Tool::Ellipse, false);
    drag(Seg({L + 60, T + 60}, {L + 360, T + 240}, 20));
    grab();
    Check(Near(px(L + 210, T + 60), cyan, 40) && Near(px(L + 210, T + 150), kGray, 12), "Elipse", "arriba %s, centro %s",
          Hex(px(L + 210, T + 60)), Hex(px(L + 210, T + 150)));
    // Línea.
    g_app.SetTool(core::Tool::Line, false);
    drag(Seg({L + 420, T + 60}, {L + 720, T + 240}, 20));
    grab();
    Check(Near(px(L + 570, T + 150), cyan, 40), "Línea", "%s", Hex(px(L + 570, T + 150)));
    // Números: un clic pone el siguiente; arrastrar añade una flecha.
    g_app.SetTool(core::Tool::Number, false);
    drag({{L + 820, T + 80}});
    drag({{L + 900, T + 80}});
    drag(Seg({L + 820, T + 200}, {L + 1000, T + 200}, 15));
    grab();
    const auto& st = g_app.Scene().Strokes();
    int n1 = st.size() >= 3 ? st[st.size() - 3].number : 0, n2 = st.size() >= 2 ? st[st.size() - 2].number : 0;
    int n3 = st.empty() ? 0 : st.back().number;
    Check(n1 == 1 && n2 == 2 && n3 == 3, "Números seguidos: 1, 2, 3", "%d, %d, %d", n1, n2, n3);
    int digit = 0;
    for (int y = (int)T + 72; y < (int)T + 88; ++y)
        for (int x = (int)L + 815; x < (int)L + 825; ++x) digit += !Near(cap.Px(x, y), cyan, 60);
    Check(Near(px(L + 820 - 10, T + 80 + 8), cyan, 40) && digit > 10, "El número se ve: círculo de color con cifra",
          "%d píxeles de cifra", digit);
    Check(!st.empty() && st.back().pts.size() == 2 && Near(px(L + 960, T + 200), cyan, 40), "Número con flecha",
          "%s", Hex(px(L + 960, T + 200)));
    g_app.ClearAll();
    // Borrador: un arrastre se deshace de una vez.
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({L + 100, T + 300}, {L + 500, T + 300}), 10, 3));
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({L + 100, T + 360}, {L + 500, T + 360}), 10, 3));
    g_app.SetTool(core::Tool::Eraser, false);
    drag(Seg({L + 300, T + 260}, {L + 300, T + 400}, 6));
    grab();
    Check(g_app.Scene().Strokes().empty() && Near(px(L + 200, T + 300), kGray, 12), "El borrador quita los trazos que toca");
    g_app.Undo();
    grab();
    Check(g_app.Scene().Strokes().size() == 2 && Near(px(L + 200, T + 360), 0xFFFFD60A, 30),
          "Deshacer devuelve todo lo borrado en un arrastre", "%zu trazos", g_app.Scene().Strokes().size());
    g_app.ClearAll();
    // Selección: clic sobre un rectángulo y arrastrar lo mueve; deshacer lo devuelve.
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Rect, {{L + 100, T + 300}, {L + 300, T + 450}}, 10, 3, 0xFF3DDC5A));
    g_app.SetTool(core::Tool::Select, false);
    drag(Seg({L + 100, T + 375}, {L + 250, T + 375}, 10));
    grab();
    Check(Near(px(L + 100, T + 375), kGray, 12) && Near(px(L + 250, T + 375), 0xFF3DDC5A, 40),
          "Seleccionar y arrastrar mueve el rectángulo", "antes %s, ahora %s", Hex(px(L + 100, T + 375)),
          Hex(px(L + 250, T + 375)));
    g_app.Undo();
    grab();
    Check(Near(px(L + 100, T + 375), 0xFF3DDC5A, 40), "Deshacer lo devuelve a su sitio");
    g_app.SetTool(core::Tool::Pen, false);
    g_app.ClearAll();
    // Texto: escribir, terminar con Esc y editarlo después (una sola acción que deshacer).
    g_app.SetTool(core::Tool::Text, false);
    drag({{L + 500, T + 350}});
    for (wchar_t ch : std::wstring(L"Hola")) g_app.Char(ch);
    g_app.Key(VK_ESCAPE);
    PumpNow();
    grab();
    const core::Stroke* tx = g_app.Scene().Strokes().empty() ? nullptr : &g_app.Scene().Strokes().back();
    int ink = tx ? countNear(core::StrokeBounds(*tx), cyan, 40) : 0;
    Check(tx && tx->tool == core::Tool::Text && tx->text == L"Hola" && ink > 40, "Texto escrito",
          "%d píxeles de color", ink);
    drag({{L + 510, T + 350}});
    g_app.Char(L'!');
    g_app.Key(VK_ESCAPE);
    PumpNow();
    size_t nText = g_app.Scene().Strokes().size();
    bool edited = nText == 1 && g_app.Scene().Strokes().back().text == L"Hola!";
    g_app.Undo();
    bool undone = g_app.Scene().Strokes().size() == 1 && g_app.Scene().Strokes().back().text == L"Hola";
    Check(edited && undone, "Editar un texto y deshacer la edición de una vez", "%zu textos", nText);
    g_app.ClearAll();
    // Forma inteligente: un rectángulo a mano, quieto medio segundo, se convierte; deshacer recupera el trazo.
    g_app.SetTool(core::Tool::Pen, false);
    cv = canvas();
    std::vector<Pt> hand;
    for (Pt q : Seg({L + 100, T + 300}, {L + 400, T + 303}, 5)) hand.push_back(q);
    for (Pt q : Seg({L + 400, T + 303}, {L + 398, T + 500}, 5)) hand.push_back(q);
    for (Pt q : Seg({L + 398, T + 500}, {L + 102, T + 497}, 5)) hand.push_back(q);
    for (Pt q : Seg({L + 102, T + 497}, {L + 101, T + 302}, 5)) hand.push_back(q);
    if (cv) {
        g_app.PointerDown(cv, hand[0]);
        for (size_t i = 1; i < hand.size(); ++i) g_app.PointerMove(cv, {hand[i]});
        Pump(750);
        g_app.PointerUp(cv);
        PumpNow();
    }
    bool shaped = !g_app.Scene().Strokes().empty() && g_app.Scene().Strokes().back().tool == core::Tool::Rect;
    g_app.Undo();
    bool original = g_app.Scene().Strokes().size() == 1 && g_app.Scene().Strokes().back().tool == core::Tool::Pen;
    Check(shaped && original, "Forma inteligente: el trazo quieto se vuelve rectángulo y Ctrl+Z lo recupera");
    g_app.ClearAll();

    // 13. Láser: sigue al cursor sin pulsar y no deja rastro.
    g_app.SetTool(core::Tool::Laser, false);
    cv = canvas();
    for (Pt q : Seg({L + 100, T + 600}, {L + 600, T + 600}, 10)) {
        if (cv) g_app.PointerHover(cv, q);
        Pump(4);
    }
    grab(120);
    double laserPx = notGray({(LONG)L + 90, (LONG)T + 586, (LONG)L + 614, (LONG)T + 614});
    Check(laserPx > 2, "Estela del láser", "%.1f %% de la franja", laserPx);
    Pump(1000);
    grab();
    Check(notGray({(LONG)L + 100, (LONG)T + 590, (LONG)L + 560, (LONG)T + 612}) < 0.5, "El láser no deja rastro al segundo");
    long commits0 = g_counters.commits;
    Pump(300);
    Check(g_counters.commits == commits0, "Con el láser quieto no se pinta", "%ld commits", g_counters.commits - commits0);
    if (cv) g_app.PointerLeave(cv);
    g_app.SetTool(core::Tool::Pen, false);

    // 14. Menú radial: privado, y se elige con un gesto (pulsar, arrastrar y soltar).
    POINT rc = {mr.left + (LONG)cx, mr.top + (LONG)cy};
    g_app.OpenRadialForTest(rc);
    Radial* radial = g_app.GetRadial();
    Pump(100);
    grab();
    RECT radR = toMon(radial->Bounds());
    double radExcluded = notGray(radR);
    SetWindowDisplayAffinity(radial->Hwnd(), WDA_NONE);
    grab();
    double radControl = notGray(radR);
    SetWindowDisplayAffinity(radial->Hwnd(), WDA_EXCLUDEFROMCAPTURE);
    Check(radExcluded < 1, "El menú radial no aparece en la captura", "%.1f %%", radExcluded);
    Check(radControl > 30, "Control: sin la exclusión, el menú radial sí aparece", "%.1f %%", radControl);
    radial->ReleaseAt(radial->ItemCenter(4));
    Check(g_app.Tool() == core::Tool::Ellipse && !radial->Visible(), "Clic en el menú radial elige herramienta");
    cv = canvas();
    if (cv) {
        g_app.RightDown(cv, rc);
        POINT target = radial->ItemCenter(Radial::kTools + 3);
        g_app.RightMove({(rc.x + target.x) / 2, (rc.y + target.y) / 2});
        g_app.RightMove(target);
        g_app.RightUp(target);
    }
    Check(g_app.ColorIndex() == 3 && !radial->Visible(), "Gesto en el menú radial elige color", "color %d",
          g_app.ColorIndex());
    if (cv) {
        g_app.RightDown(cv, rc);
        POINT target = radial->ItemCenter(Radial::kTools - 1);
        g_app.RightUp(target);
    }
    Check(g_app.Tool() == core::Tool::Censor, "Gesto en el menú radial elige la censura");
    g_app.SetTool(core::Tool::Pen, false);
    g_app.SetColor(0, false);

    // 15. Copiar: la imagen lleva las anotaciones y no la barra.
    bool hadText = false;
    std::wstring userClip = SaveClipboardText(&hadText);
    Pt cp0 = {L + 200, T + 200};
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg(cp0, cp0 + Pt{300, 0}), 12, 4));
    RECT bb3 = bar->Bounds();
    int bw3 = bb3.right - bb3.left, bh3 = bb3.bottom - bb3.top;
    int bx3 = (int)(L + std::max(0, (int)(zone.right - zone.left - bw3) / 2)), by3 = (int)(T + 400);
    bar->SetBounds(mr.left + bx3, mr.top + by3, bw3, bh3);
    Pump(100);
    g_app.CopyScreen(false);
    int iw = 0, ih = 0;
    std::vector<uint32_t> img;
    bool gotImg = ClipboardImage(&iw, &ih, &img);
    auto ipx = [&](float x, float y) { return img[(size_t)y * iw + (size_t)x]; };
    Check(gotImg && iw == mw && ih == mh, "Copiar deja el monitor entero en el portapapeles", "%dx%d", iw, ih);
    Check(ClipboardHasPng(), "También como PNG");
    if (gotImg && iw == mw) {
        Check(Near(ipx(cp0.x + 150, cp0.y), 0xFFFFD60A, 30), "La copia lleva el trazo", "%s", Hex(ipx(cp0.x + 150, cp0.y)));
        long k = 0, n = 0;
        for (int y = by3 + 3; y < by3 + bh3 - 3; y += 2)
            for (int x = bx3 + 3; x < bx3 + bw3 - 3; x += 2, ++n) k += !Near(ipx((float)x, (float)y), kGray, 12);
        Check(n && k * 100 < n, "La copia no lleva la barra", "%.1f %%", n ? 100.0 * k / n : 0.0);
    }
    // Recorte: un marco privado mientras se arrastra; la copia tiene su tamaño.
    g_app.CopyScreen(true);
    cv = canvas();
    if (cv) {
        g_app.PointerDown(cv, {L + 600, T + 100});
        g_app.PointerMove(cv, {{L + 900, T + 250}});
        Pump(100);
        grab();
        RECT frame = {(LONG)L + 596, (LONG)T + 96, (LONG)L + 904, (LONG)T + 254};
        Check(notGray(frame) < 1, "El marco del recorte no aparece en la captura", "%.1f %%", notGray(frame));
        g_app.PointerUp(cv);
    }
    gotImg = ClipboardImage(&iw, &ih, &img);
    Check(gotImg && iw == 300 && ih == 150, "Copiar un recorte", "%dx%d", iw, ih);
    RestoreClipboardText(hadText, userClip);
    bar->PlaceOnMonitor(hmon);
    g_app.ClearAll();
    g_app.LeaveDraw();
    PumpNow();

    // 16. Foco: sigue al cursor también en modo ratón, sin bloquear los clics, en círculo y en rectángulo.
    POINT cursor0;
    GetCursorPos(&cursor0);
    POINT fa = {mr.left + (LONG)(L + 300), mr.top + (LONG)(T + 350)}, fb = {mr.left + (LONG)(L + 900), mr.top + (LONG)(T + 350)};
    MoveMouse(fa);
    Pump(100);
    g_app.SetFocus(true);
    Pump(150);
    grab();
    float fd = 0;
    for (const App::Monitor& m : g_app.Monitors())
        if (m.surface == surface) fd = 240.f / core::ScaleTo720(mw, mh);
    auto lum = [&](POINT p) { return G(px((float)(p.x - mr.left), (float)(p.y - mr.top))); };
    POINT side = {fa.x + (LONG)(fd * 0.7f), fa.y};  // dentro del rectángulo, fuera del círculo
    int inA = lum(fa), outB = lum(fb), sideCircle = lum(side);
    Check(g_app.FocusOn() && !g_app.Drawing() && inA > 180 && outB < 110, "Foco: oscurece fuera y deja ver dentro",
          "dentro %d, fuera %d", inA, outB);
    Check(sideCircle < 110, "Foco circular", "a %.0f px del centro: %d", fd * 0.7f, sideCircle);
    Check(WindowFromPoint(fa) == back && WindowFromPoint(fb) == back, "Con el foco, los clics llegan a la ventana de debajo");
    Check(g_app.RawInputActive(), "El foco escucha el movimiento del ratón (solo el ratón)");
    MoveMouse(fb);
    Pump(150);
    grab();
    Check(lum(fb) > 180 && lum(fa) < 110, "El foco sigue al cursor en modo ratón", "nuevo %d, antiguo %d", lum(fb),
          lum(fa));
    MoveMouse(fa);
    Pump(150);
    g_app.SetFocusRect(true);
    Pump(150);
    grab();
    Check(lum(fa) > 180 && lum(side) > 180 && lum(fb) < 110, "Foco rectangular", "lado %d", lum(side));
    g_app.SetFocusRect(false);
    g_app.SetFocus(false);
    Pump(150);
    grab();
    Check(!g_app.RawInputActive() && lum(fb) > 180, "Al quitar el foco se deja de escuchar el ratón y no oscurece");
    MoveMouse(cursor0);
    Pump(100);
    Check(g_app.CanvasCount() == 0, "Sin foco ni anotaciones no queda lienzo", "%d", g_app.CanvasCount());

    // 25. Láser en modo ratón (Ctrl+Alt+L): sigue al cursor sin quitar los clics a la ventana de debajo.
    {
        g_app.SetColor(0, false);
        POINT la = {mr.left + (LONG)(L + 200), mr.top + (LONG)(T + 500)};
        RECT trailBox = {(LONG)L + 180, (LONG)T + 480, (LONG)L + 720, (LONG)T + 520};
        MoveMouse(la);
        Pump(100);
        g_app.SetPointer(true);
        Check(g_app.PointerOn() && g_app.RawInputActive() && !g_app.Drawing(),
              "Ctrl+Alt+L: láser en modo ratón, escuchando solo el ratón");
        for (int i = 1; i <= 25; ++i) {
            MoveMouse({la.x + i * 20, la.y});
            Pump(12);
        }
        Pump(30);
        grab(150);
        double trail = notGray(trailBox);
        POINT tip = {la.x + 500, la.y};
        uint32_t tipPx = px((float)(tip.x - mr.left), (float)(tip.y - mr.top));
        Check(trail > 5 && !Near(tipPx, kGray, 12), "El láser sigue al cursor en modo ratón",  // punta de centro blanco
              "%.1f %% de la franja, punta %s", trail, Hex(tipPx));
        Check(WindowFromPoint(tip) == back, "Con el láser, los clics llegan a la ventana de debajo");
        Pump(800);  // la estela se apaga; la punta se queda bajo el cursor
        grab();
        RECT behind = {(LONG)L + 180, (LONG)T + 480, (LONG)L + 600, (LONG)T + 520};
        Counters lc = g_counters;
        Pump(500);
        Check(notGray(behind) < 1 && ActiveTimers() == 0 && g_counters.commits == lc.commits,
              "Quieto: la estela se apaga y no se pinta ni queda temporizador", "%.1f %%, %d temporizadores, %ld commits",
              notGray(behind), ActiveTimers(), g_counters.commits - lc.commits);
        g_app.SetPointer(false);
        Pump(150);
        grab();
        uint32_t after = px((float)(tip.x - mr.left), (float)(tip.y - mr.top));
        Check(!g_app.RawInputActive() && Near(after, kGray, 12) && g_app.CanvasCount() == 0,
              "Al apagarlo no queda láser, ni lienzo, ni entrada en bruto", "%s", Hex(after));
        MoveMouse(cursor0);
        Pump(100);
    }

    // ================================================================ Fase 3
    // Fondo gris en todo el monitor: la imagen ampliada solo enseña cosas conocidas.
    HWND full = MakeBackground(mr);
    POINT center = {mr.left + (LONG)cx, mr.top + (LONG)cy};
    MoveMouse(center);
    Pump(250);
    auto privateMb = [] {
        PROCESS_MEMORY_COUNTERS_EX pm{};
        pm.cb = sizeof pm;
        K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm);
        return pm.PrivateUsage / 1048576.0;
    };
    // Marcas del contenido de la pantalla (ventanas, no trazos): dos cuadros azules a ±100 px del centro.
    auto mark = [&](float x, float y) {
        RECT r = {mr.left + (LONG)x - 10, mr.top + (LONG)y - 10, mr.left + (LONG)x + 10, mr.top + (LONG)y + 10};
        HWND h = MakeSecret(r);  // tablero blanco y negro: se reconoce a cualquier escala
        return h;
    };
    // Píxeles «del secreto» (blanco o negro puros, o el rojo del texto) en todo el monitor.
    RECT leakBox{};  // dónde estaban los píxeles «secretos» del peor fotograma (para saber si es el secreto u otra cosa)
    auto secretPixels = [&](int step, RECT* where = nullptr) {
        long n = 0;
        RECT b = {mw, mh, -1, -1};
        for (int y = 0; y < mh; y += step)
            for (int x = 0; x < mw; x += step) {
                uint32_t p = cap.Px(x, y);
                bool hit = (R(p) > 245 && G(p) > 245 && B(p) > 245) || (R(p) < 10 && G(p) < 10 && B(p) < 10) ||
                           Near(p, 0xFFE61414, 40);
                if (hit) {
                    ++n;
                    b = {std::min(b.left, (LONG)x), std::min(b.top, (LONG)y), std::max(b.right, (LONG)x + 1), std::max(b.bottom, (LONG)y + 1)};
                }
            }
        if (where) *where = b;
        return n;
    };
    auto markAt = [&](float x, float y) {  // ¿se ve el tablero de una marca alrededor de (x, y)?
        int bw = 0, bk = 0;
        for (int dy = -8; dy <= 8; dy += 2)
            for (int dx = -8; dx <= 8; dx += 2) {
                uint32_t p = px(x + dx, y + dy);
                bw += R(p) > 230 && G(p) > 230;
                bk += R(p) < 30 && G(p) < 30;
            }
        return bw > 3 && bk > 3;
    };

    // 17. Zoom congelado: amplía alrededor del cursor, con la imagen tomada antes de enseñarse.
    HWND markA = mark(cx - 100, cy), markB = mark(cx + 100, cy);
    Pump(200);
    grab();
    Check(markAt(cx - 100, cy) && markAt(cx + 100, cy) && !markAt(cx - 200, cy), "Control: las marcas se ven en su sitio");
    double memBefore = privateMb();
    g_app.ToggleFrozenZoom();
    Pump(450);  // la animación de entrada dura 0,2 s
    double memZoom = privateMb();
    grab();
    Check(g_app.Zooming() && std::fabs(g_app.View().zoom - 2) < 0.01f, "El zoom se abre a 2x", "%.2fx", g_app.View().zoom);
    Check(markAt(cx - 200, cy) && markAt(cx + 200, cy) && !markAt(cx - 100, cy),
          "Zoom: las marcas salen al doble de distancia del cursor");
    DestroyWindow(markA);
    DestroyWindow(markB);
    Pump(250);
    grab();
    Check(markAt(cx - 200, cy) && markAt(cx + 200, cy), "La imagen está congelada: quitar las marcas no cambia lo que se ve");
    Check(memZoom - memBefore < 20, "Memoria con el zoom abierto", "+%.1f MB", memZoom - memBefore);
    // Quieto: ni pintados ni temporizadores.
    Pump(200);
    Counters z0 = g_counters;
    Pump(1000);
    Check(g_counters.commits == z0.commits && g_counters.draws == z0.draws && ActiveTimers() == 0,
          "Con el zoom abierto y el ratón quieto no se pinta nada", "%ld commits, %d temporizadores",
          g_counters.commits - z0.commits, ActiveTimers());
    // Dibujar sobre el zoom: se ve donde se dibuja, nítido, y se guarda en coordenadas de la imagen.
    g_app.SetTool(core::Tool::Pen, false);
    g_app.SetColor(0, false);
    Pt zs0 = {cx - 150, cy + 120}, zs1 = {cx + 150, cy + 120};
    drag(Seg(zs0, zs1));
    grab();
    Check(Near(px(cx, cy + 120), 0xFFFFD60A, 30), "Lo dibujado en el zoom aparece encima", "%s", Hex(px(cx, cy + 120)));
    const core::Stroke* zst = g_app.FrozenScene().Strokes().empty() ? nullptr : &g_app.FrozenScene().Strokes().back();
    Check(zst && std::fabs(zst->pts.front().x - (cx - 75)) < 1.5f && std::fabs(zst->pts.front().y - (cy + 60)) < 1.5f &&
              std::fabs(zst->width - g_app.WidthPxFor(surface) / 2) < 0.01f,
          "El trazo se guarda en coordenadas de la imagen", "x %.1f", zst ? zst->pts.front().x : -1.f);
    Check(g_app.Scene().Strokes().empty() && g_app.CanUndo(), "Historial propio: la pantalla no recibe el trazo");
    // Rueda: amplía; con Ctrl, cambia el grosor y no la ampliación.
    float z1 = g_app.View().zoom;
    g_app.Wheel(120);
    PumpNow();
    float z2 = g_app.View().zoom;
    Check(std::fabs(z2 - z1 * 1.25f) < 0.01f, "La rueda amplía de 1,25 en 1,25", "%.2fx -> %.2fx", z1, z2);
    INPUT ctrl[2] = {};
    ctrl[0].type = ctrl[1].type = INPUT_KEYBOARD;
    ctrl[0].ki.wVk = ctrl[1].ki.wVk = VK_CONTROL;
    ctrl[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &ctrl[0], sizeof(INPUT));
    Pump(80);
    int w0 = g_app.WidthRef();
    g_app.Wheel(120);
    PumpNow();
    int w1 = g_app.WidthRef();
    SendInput(1, &ctrl[1], sizeof(INPUT));
    Pump(80);
    Check(w1 == w0 + 1 && std::fabs(g_app.View().zoom - z2) < 0.001f, "Ctrl+rueda en el zoom cambia el grosor",
          "grosor %d -> %d, %.2fx", w0, w1, g_app.View().zoom);
    g_app.SetWidth(w0);
    g_app.Wheel(-120);
    PumpNow();
    // Mover el ratón recorre la imagen; en el borde se ve el borde.
    MoveMouse({mr.left + 2, center.y});
    Pump(200);
    Check(g_app.View().offset.x < 2.5f, "Llevar el cursor al borde enseña el borde de la imagen", "offset %.1f",
          g_app.View().offset.x);
    MoveMouse(center);
    Pump(200);
    // Esc sale: lo dibujado se descarta y la imagen se libera.
    g_app.Key(VK_ESCAPE);
    Pump(400);
    grab();
    Check(!g_app.Zooming() && g_app.FrozenScene().Strokes().empty() && Near(px(cx, cy + 120), kGray, 12),
          "Al salir del zoom, lo dibujado en él desaparece");
    Check(!g_app.Drawing(), "Salir del zoom abierto desde el modo ratón vuelve al ratón");
    Pump(300);
    double memAfter = privateMb();
    // Que no crezca con cada uso (subir la imagen de una vez dejaba 13 MB al controlador).
    for (int i = 0; i < 2; ++i) {
        g_app.ToggleFrozenZoom();
        Pump(400);
        g_app.Key(VK_ESCAPE);
        Pump(500);
    }
    double memAgain = privateMb();
    Line("  memoria privada: antes del zoom %.1f MB, abierto %.1f, al salir %.1f, tras dos zooms más %.1f", memBefore, memZoom,
         memAfter, memAgain);
    Check(memAfter - memBefore < 3, "Al salir del zoom no queda memoria", "%+.1f MB respecto a antes", memAfter - memBefore);
    Check(memAgain - memAfter < 2, "El zoom no acumula memoria con cada uso", "%+.1f MB en dos usos más",
          memAgain - memAfter);
    Check(g_app.CanvasCount() == 0 && ActiveTimers() == 0, "Tras el zoom no queda lienzo ni temporizador", "%d, %d",
          g_app.CanvasCount(), ActiveTimers());

    // 18. Zoom y congelar sobre una censura: ningún fotograma deja ver lo tapado.
    RECT secM = {(LONG)cx - 160, (LONG)cy - 70, (LONG)cx + 160, (LONG)cy + 70};
    RECT secS = secM;
    OffsetRect(&secS, mr.left, mr.top);
    HWND secret2 = MakeSecret(secS);
    Pump(200);
    grab();
    Check(secretPixels(2) > 1000, "Control: el secreto se ve sin censura", "%ld píxeles", secretPixels(2));
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Censor, {{(float)secM.left - 10, (float)secM.top - 10},
                                                                    {(float)secM.right + 10, (float)secM.bottom + 10}},
                                               0, 0, 0xFF000000));
    long zf = 0, zbad = 0, zworst = 0;
    auto leakFrame = [&] {
        RECT b;
        long n = secretPixels(3, &b);
        ++zf;
        if (n) ++zbad;
        if (n > zworst) leakBox = b;
        zworst = std::max(zworst, n);
    };
    auto watchAll = [&](DWORD ms, const std::function<void()>& action) {
        bool done = false;
        cap.Grab(ms, [&] {
            if (!done) {
                done = true;
                action();
            }
            PumpNow();
        }, leakFrame);
    };
    grab();
    leakFrame();
    watchAll(500, [&] { g_app.ToggleFrozenZoom(); });                         // entrada animada
    watchAll(400, [&] { MoveMouse({center.x + 300, center.y + 150}); });  // recorrer la imagen
    watchAll(300, [&] { g_app.Wheel(120); });                             // ampliar
    watchAll(300, [&] { g_app.Wheel(120); });
    watchAll(400, [&] { MoveMouse({center.x - 400, center.y - 200}); });
    watchAll(500, [&] { g_app.Key(VK_ESCAPE); });                         // salida animada
    Check(zf > 10 && zbad == 0, "Zoom sobre una censura: tapa en todos los fotogramas", "%ld fotogramas, %ld con fugas (máx. %ld)",
          zf, zbad, zworst);
    MoveMouse(center);
    Pump(150);
    // Congelar: la misma imagen a 1x, y tapando también.
    long zf0 = zf;
    watchAll(300, [&] { g_app.ToggleFreeze(); });
    Check(g_app.FrozenStill() && std::fabs(g_app.View().zoom - 1) < 0.001f, "Congelar fija la imagen a 1x");
    DestroyWindow(secret2);  // la ventana se va, pero la imagen congelada no cambia
    Pump(250);
    grab();
    int stillCensor = countNear({(float)secM.left, (float)secM.top, (float)secM.right, (float)secM.bottom}, kCensorBase, 4);
    Check(stillCensor > 1000, "Con la pantalla congelada, lo de debajo puede cambiar sin que se vea", "%d píxeles de censura",
          stillCensor);
    drag(Seg({cx - 100, cy + 200}, {cx + 100, cy + 200}));
    grab();
    Check(Near(px(cx, cy + 200), 0xFFFFD60A, 30) && g_app.Scene().Strokes().size() == 1,
          "Se dibuja sobre la pantalla congelada, en su propio historial");
    g_app.Wheel(120);  // en congelar, la rueda es el grosor
    PumpNow();
    Check(std::fabs(g_app.View().zoom - 1) < 0.001f, "En congelar la rueda no amplía");
    g_app.SetWidth(w0);
    watchAll(300, [&] { g_app.ToggleFreeze(); });
    Check(zbad == 0 && !g_app.FrozenStill(), "Congelar y soltar sobre una censura: tapa en todos los fotogramas",
          "%ld fotogramas", zf - zf0);
    g_app.ClearAll();
    g_app.ConfirmClearCensors(true);
    bar = g_app.GetBar();
    bar->confirm.Close();
    Pump(150);

    // 18b. Zoom en vivo: la lupa de Windows amplía la pantalla entera, y la captura lo ve.
    {
        bool wasDrawing = g_app.Drawing();
        HWND la = mark(cx - 100, cy), lb = mark(cx + 100, cy);
        MoveMouse(center);
        Pump(250);
        float mz = 0;
        int mx = 0, my = 0;
        g_app.ToggleZoom();
        Pump(450);  // la animación de entrada dura 0,2 s
        bool magOn = MagnifierTransform(&mz, &mx, &my);
        grab();
        Check(g_app.LiveZooming() && !g_app.LiveAnimating() && magOn && std::fabs(mz - 2) < 0.01f,
              "El zoom en vivo se abre a 2x con la lupa de Windows", "%.2fx en (%d, %d)", mz, mx, my);
        Check(!g_app.Zooming() && g_app.Drawing(), "El zoom en vivo no congela la pantalla");
        Check(markAt(cx - 200, cy) && markAt(cx + 200, cy) && !markAt(cx - 100, cy),
              "Zoom en vivo: la captura ve la pantalla ampliada alrededor del cursor");
        DestroyWindow(lb);
        Pump(250);
        grab();
        Check(markAt(cx - 200, cy) && !markAt(cx + 200, cy), "Zoom en vivo: lo de debajo sigue moviéndose");
        Pump(200);
        Counters l0 = g_counters;
        Pump(1000);
        Check(g_counters.commits == l0.commits && ActiveTimers() == 0, "Con el zoom en vivo y el ratón quieto no se hace nada",
              "%ld commits, %d temporizadores", g_counters.commits - l0.commits, ActiveTimers());
        g_app.Wheel(120);
        PumpNow();
        MagnifierTransform(&mz, &mx, &my);
        Check(std::fabs(mz - 2.5f) < 0.01f, "En el zoom en vivo la rueda amplía", "%.2fx", mz);
        for (int i = 0; i < 8; ++i) g_app.Wheel(120);
        PumpNow();
        MagnifierTransform(&mz, &mx, &my);
        Check(std::fabs(mz - core::kZoomMax) < 0.01f, "El zoom en vivo llega como mucho a 4x", "%.2fx", mz);
        for (int i = 0; i < 3; ++i) g_app.Wheel(-120);
        PumpNow();
        // El cursor en un borde enseña ese borde; la vista sigue al cursor sin temporizadores.
        MoveMouse({mr.left + 2, mr.top + 2});
        Pump(200);
        MagnifierTransform(&mz, &mx, &my);
        Check(mx - mr.left < 3 && my - mr.top < 3 && ActiveTimers() == 0, "Llevar el cursor a una esquina enseña esa esquina",
              "(%d, %d)", mx - mr.left, my - mr.top);
        MoveMouse({mr.right - 3, mr.bottom - 3});
        Pump(200);
        MagnifierTransform(&mz, &mx, &my);
        Check(std::fabs(mx - mr.left + mw / mz - mw) < 3 && std::fabs(my - mr.top + mh / mz - mh) < 3,
              "Y la esquina contraria, la contraria", "(%d, %d) a %.2fx", mx - mr.left, my - mr.top, mz);
        MoveMouse(center);
        Pump(200);
        g_app.Key('Z');  // las teclas de herramienta no hacen nada
        Check(g_app.LiveZooming(), "Las teclas de la pizarra no cierran el zoom en vivo");
        g_app.Key(VK_ESCAPE);
        Pump(400);
        bool still = MagnifierTransform(&mz, &mx, &my);
        grab();
        Check(!g_app.LiveZooming() && !still && markAt(cx - 100, cy) && !markAt(cx - 200, cy),
              "Esc sale del zoom en vivo y la pantalla vuelve a 1x");
        Check(g_app.Drawing() == wasDrawing && ActiveTimers() == 0 && (wasDrawing || g_app.CanvasCount() == 0),
              "Tras el zoom en vivo no queda temporizador ni lienzo, y se vuelve al modo de antes", "%d temporizadores, %d lienzos",
              ActiveTimers(), g_app.CanvasCount());

        // Un clic congela la pantalla tal como se ve (la captura sale ya ampliada) y empieza el trazo: sin saltos.
        g_app.SetTool(core::Tool::Pen, false);
        g_app.SetColor(0, false);
        g_app.ToggleZoom();
        Pump(450);
        core::ZoomView lv = g_app.LiveView();
        size_t screenStrokes = g_app.Scene().Strokes().size();
        long cf = 0, cbad = 0;
        std::string seen;  // qué se ve en cada fotograma: 1, 2 o 4 aumentos (por dónde sale la marca)
        bool clicked = false;
        cv = canvas();
        cap.Grab(
            400,
            [&] {
                if (!clicked && cv) {
                    clicked = true;
                    g_app.PointerDown(cv, {cx, cy});
                }
                PumpNow();
            },
            [&] {
                ++cf;
                bool m1 = markAt(cx - 100, cy), m2 = markAt(cx - 200, cy), m4 = markAt(cx - 400, cy);
                cbad += !(m2 && !m1 && !m4);
                seen += m2 && !m1 && !m4 ? '2' : m1 && !m2 ? '1' : m4 && !m2 ? '4' : '?';
            });
        for (int i = 1; i <= 10 && cv; ++i) {
            g_app.PointerMove(cv, {{cx + i * 10.f, cy}});
            PumpNow();
        }
        if (cv) g_app.PointerUp(cv);
        bool magAfter = MagnifierTransform(&mz, &mx, &my);
        grab();
        Check(g_app.Zooming() && !g_app.LiveZooming() && std::fabs(g_app.View().zoom - 1) < 0.001f &&
                  markAt(cx - 200, cy) && !markAt(cx - 100, cy),
              "Un clic en el zoom en vivo congela lo que se ve, a la misma ampliación", "vista %.2fx; en vivo %.2fx",
              g_app.View().zoom, lv.zoom);
        Check(!magAfter, "Al congelar se quita la lupa de Windows");
        Check(clicked && cf >= 2 && cbad == 0, "Al congelar no salta nada: la pantalla se ve igual en todos los fotogramas",
              "%ld fotogramas, %ld distintos: %s", cf, cbad, seen.c_str());
        Check(g_app.FrozenScene().Strokes().size() == 1 && g_app.Scene().Strokes().size() == screenStrokes &&
                  Near(px(cx + 50, cy), 0xFFFFD60A, 30),
              "Y el clic empieza el trazo, en el historial del zoom", "%s", Hex(px(cx + 50, cy)));
        // Al salir, la imagen se encoge hasta su sitio y debajo queda la pantalla de verdad.
        g_app.Key(VK_ESCAPE);
        Pump(400);
        grab();
        Check(!g_app.Zooming() && g_app.Drawing() == wasDrawing && ActiveTimers() == 0 && markAt(cx - 100, cy) &&
                  !markAt(cx - 200, cy) && Near(px(cx + 50, cy), kGray, 12),
              "Esc sale del zoom congelado, la pantalla vuelve a su sitio y al modo de antes del zoom en vivo");
        DestroyWindow(la);

        // Sobre una censura: ningún fotograma deja ver lo tapado, ni al entrar, ni al moverse, ni al salir.
        HWND secretL = MakeSecret(secS);
        Pump(200);
        g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Censor, {{(float)secM.left - 10, (float)secM.top - 10},
                                                                        {(float)secM.right + 10, (float)secM.bottom + 10}},
                                                   0, 0, 0xFF000000));
        zf = zbad = zworst = 0;
        grab();
        leakFrame();
        watchAll(500, [&] { g_app.ToggleZoom(); });
        watchAll(400, [&] { MoveMouse({center.x + 300, center.y + 150}); });
        watchAll(300, [&] { g_app.Wheel(120); });
        watchAll(300, [&] { g_app.Wheel(120); });
        watchAll(400, [&] { MoveMouse({center.x - 400, center.y - 200}); });
        watchAll(500, [&] { g_app.Key(VK_ESCAPE); });
        Check(zf > 10 && zbad == 0, "Zoom en vivo sobre una censura: tapa en todos los fotogramas",
              "%ld fotogramas, %ld con fugas (máx. %ld)", zf, zbad, zworst);
        Check(!g_app.LiveZooming() && !MagnifierTransform(&mz, &mx, &my), "Y al final la pantalla está a 1x");
        // Ctrl+Alt+Z con la pantalla congelada: el zoom es sobre la imagen congelada, como siempre.
        g_app.ToggleFreeze();
        Pump(200);
        g_app.ToggleZoom();
        Pump(400);
        Check(g_app.Zooming() && !g_app.LiveZooming(), "Con la pantalla congelada, el zoom es sobre la imagen congelada");
        g_app.Key(VK_ESCAPE);
        Pump(400);
        DestroyWindow(secretL);
        g_app.ClearAll();
        g_app.ConfirmClearCensors(true);
        bar = g_app.GetBar();
        if (bar) bar->confirm.Close();
        MoveMouse(center);
        Pump(150);
    }

    // 19. Pizarra: fondo, páginas, historial y «Borrar todo» por página.
    Pt sp0 = {cx - 300, cy - 200};
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg(sp0, sp0 + Pt{200, 0}), 12, 4, 0xFF00D8FF));
    g_app.SetBoardStyle(BoardStyle::Dark);
    g_app.SetBoardGrid(false);
    g_app.ToggleBoard();
    Pump(150);
    grab();
    uint32_t boardBg = px(cx, cy);
    Check(g_app.OnBoard() && Near(boardBg, 0xFF1C1E21, 6), "Pizarra oscura: tapa el escritorio", "%s", Hex(boardBg));
    Check(Near(px(sp0.x + 100, sp0.y), 0xFF1C1E21, 6), "Los trazos de la pantalla no salen en la pizarra", "%s",
          Hex(px(sp0.x + 100, sp0.y)));
    auto gridDiff = [&] {  // píxeles de una fila que se apartan del fondo
        int n = 0;
        for (int x = 0; x < mw; ++x) n += !Near(px((float)x, cy + 7), boardBg, 4);
        return n;
    };
    int noGrid = gridDiff();
    g_app.SetBoardGrid(true);
    Pump(100);
    grab();
    int withGrid = gridDiff();
    Check(noGrid == 0 && withGrid > 10, "Cuadrícula opcional", "%d -> %d píxeles de línea en una fila", noGrid, withGrid);
    g_app.SetBoardGrid(false);
    drag(Seg({cx - 100, cy}, {cx + 100, cy}));
    grab();
    Check(Near(px(cx, cy), 0xFFFFD60A, 30) && g_app.BoardScene().HasStrokes(0), "Se dibuja en la página 1");
    g_app.Key(VK_NEXT);
    Pump(100);
    grab();
    Check(g_app.Page() == 1 && Near(px(cx, cy), boardBg, 6), "AvPág: página nueva y vacía", "página %d", g_app.Page() + 1);
    drag(Seg({cx - 100, cy + 100}, {cx + 100, cy + 100}));
    g_app.Key(VK_PRIOR);
    Pump(100);
    grab();
    Check(g_app.Page() == 0 && Near(px(cx, cy), 0xFFFFD60A, 30) && Near(px(cx, cy + 100), boardBg, 6),
          "Cada página enseña solo lo suyo");
    g_app.Key(VK_NEXT);
    Pump(50);
    g_app.ClearAll();
    Pump(100);
    Check(!g_app.BoardScene().HasStrokes(1) && g_app.BoardScene().HasStrokes(0) && g_app.Scene().Strokes().size() == 1,
          "«Borrar todo» en la pizarra limpia solo la página actual",
          "pág. 1: %d, pág. 2: %d, pantalla: %zu", (int)g_app.BoardScene().HasStrokes(0),
          (int)g_app.BoardScene().HasStrokes(1), g_app.Scene().Strokes().size());
    g_app.Undo();
    Pump(50);
    Check(g_app.BoardScene().HasStrokes(1), "Deshacer devuelve la página borrada");
    g_app.Key(VK_PRIOR);
    g_app.Undo();  // deshace el trazo de la página 2: la pizarra la enseña
    Pump(100);
    Check(g_app.Page() == 1 && !g_app.BoardScene().HasStrokes(1), "Deshacer algo de otra página la enseña",
          "página %d", g_app.Page() + 1);
    g_app.Redo();
    // Translúcida: se ve el escritorio atenuado y la censura de la pantalla sigue tapando.
    RECT sec3M = {(LONG)cx + 200, (LONG)cy - 300, (LONG)cx + 480, (LONG)cy - 160};
    RECT sec3S = sec3M;
    OffsetRect(&sec3S, mr.left, mr.top);
    g_app.LeaveSpace();
    HWND secret3 = MakeSecret(sec3S);
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Censor, {{(float)sec3M.left - 10, (float)sec3M.top - 10},
                                                                    {(float)sec3M.right + 10, (float)sec3M.bottom + 10}},
                                               0, 0, 0xFF000000));
    // La ventana secreta, «siempre encima», se ha creado después del lienzo y le queda delante: se reordena como
    // haría la app con la de otro programa (KeepOnTop, que no mira las ventanas de este proceso).
    for (const App::Monitor& m : g_app.Monitors())
        if (m.canvas) m.canvas->Raise();
    Pump(100);
    g_app.SetBoardStyle(BoardStyle::Translucent);
    zf = zbad = zworst = 0;
    watchAll(400, [&] { g_app.ToggleBoard(); });
    uint32_t tr = px(cx - 450, cy + 250);
    Check(g_app.OnBoard() && R(tr) > 40 && R(tr) < 120, "Pizarra translúcida: el escritorio se ve atenuado", "%s", Hex(tr));
    Check(!Near(px(sp0.x + 100, sp0.y), 0xFF00D8FF, 60), "Translúcida: los trazos de la pantalla no salen",
          "%s", Hex(px(sp0.x + 100, sp0.y)));
    watchAll(300, [&] { g_app.LeaveSpace(); });
    Check(zbad == 0, "Pizarra translúcida: la censura sigue tapando",
          "%ld fotogramas, %ld con fugas (máx. %ld px en %ld,%ld-%ld,%ld; el secreto está en %ld,%ld-%ld,%ld)", zf, zbad, zworst,
          leakBox.left, leakBox.top, leakBox.right, leakBox.bottom, sec3M.left, sec3M.top, sec3M.right, sec3M.bottom);
    grab();
    Check(Near(px(sp0.x + 100, sp0.y), 0xFF00D8FF, 40), "Al salir de la pizarra vuelven los trazos de la pantalla");
    g_app.SetBoardStyle(BoardStyle::Dark);
    g_app.ClearAll();
    g_app.ConfirmClearCensors(true);
    bar = g_app.GetBar();
    bar->confirm.Close();
    DestroyWindow(secret3);
    g_app.LeaveDraw();
    Pump(150);

    // 20. Cuenta atrás: la ve quien mira, cambia cada segundo y al terminar no queda nada.
    auto clockPixels = [&] {
        int n = 0;
        for (int y = 0; y < mh / 4; ++y)
            for (int x = mw * 3 / 4; x < mw; ++x) n += R(cap.Px(x, y)) > 240 && G(cap.Px(x, y)) > 240 && B(cap.Px(x, y)) > 240;
        return n;
    };
    auto clockShot = [&] {
        std::vector<uint32_t> v;
        for (int y = 0; y < mh / 4; y += 2)
            for (int x = mw * 3 / 4; x < mw; x += 2) v.push_back(cap.Px(x, y));
        return v;
    };
    grab();
    int clockBase = clockPixels();
    g_app.StartCountdown(3);
    Pump(200);
    grab();
    int digits = clockPixels();
    std::vector<uint32_t> shotA = clockShot();
    Check(g_app.CountdownOn() && digits > 200 && g_app.CountdownShown() == 3, "La cuenta atrás se ve en la captura",
          "%d píxeles de cifra, %d s", digits, g_app.CountdownShown());
    Pump(1100);
    grab();
    Check(clockShot() != shotA && g_app.CountdownShown() < 3, "Cambia cada segundo", "%d s", g_app.CountdownShown());
    Check(ActiveTimers() == 1, "Mientras corre, un solo temporizador", "%d", ActiveTimers());
    Pump(5000);  // lo que queda, el parpadeo final (2,4 s) y un margen
    grab();
    Check(!g_app.CountdownOn() && clockPixels() <= clockBase && ActiveTimers() == 0 && g_app.CanvasCount() == 0,
          "Al terminar no queda ni la cuenta, ni temporizador, ni lienzo", "%d píxeles, %d temporizadores, %d lienzos, %s",
          clockPixels(), ActiveTimers(), g_app.CanvasCount(), g_app.CountdownOn() ? "sigue" : "parada");
    g_app.StartCountdown(60);
    Pump(100);
    bool clockStarted = g_app.CountdownOn();
    g_app.EnterDraw(hmon);
    PumpNow();
    bool drawingNow = g_app.Drawing();
    g_app.Key(VK_ESCAPE);
    PumpNow();
    Check(!g_app.CountdownOn() && g_app.Drawing(), "Esc para la cuenta atrás antes de salir del modo dibujo",
          "empezó %d, dibujando %d -> %d", clockStarted, drawingNow, g_app.Drawing());
    g_app.StartCountdown(60);
    Pump(100);
    cv = canvas();
    Pt clockPt = {mw - 60.f, 60.f};
    if (cv) g_app.PointerDown(cv, clockPt);
    PumpNow();
    if (cv && g_app.CountdownOn()) g_app.PointerUp(cv);
    Check(!g_app.CountdownOn() && g_app.Scene().Strokes().empty(), "Un clic en la cuenta atrás la para (sin dibujar)",
          "lienzo %d, cuenta %d", cv != nullptr, g_app.CountdownOn());
    g_app.StopCountdown();
    g_app.LeaveDraw();
    Pump(100);

    // 21. Notas privadas: no salen en la captura, solo reciben clics al escribir y se guardan solas.
    wchar_t tmpDir[MAX_PATH];
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring testDir = std::wstring(tmpDir) + L"PizarraPrueba";
    CreateDirectoryW(testDir.c_str(), nullptr);
    std::wstring notesFile = testDir + L"\\notas.txt";
    DeleteFileW(notesFile.c_str());
    g_app.SetNotesPathForTest(notesFile);
    HWND fgBefore = GetForegroundWindow();
    g_app.ToggleNotes();
    Pump(200);
    Notes* notes = g_app.GetNotes();
    Check(notes && notes->Visible() && notes->Editing(), "Ctrl+Alt+N abre las notas para escribir");
    if (notes) {
        RECT nr;
        GetWindowRect(notes->Hwnd(), &nr);
        int nw = nr.right - nr.left, nh = nr.bottom - nr.top;
        RECT inZone = {mr.left + (LONG)cx - nw / 2, mr.top + (LONG)cy - nh / 2, mr.left + (LONG)cx + nw / 2, mr.top + (LONG)cy + nh / 2};
        SetWindowPos(notes->Hwnd(), nullptr, inZone.left, inZone.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(notes->EditHwnd(), EM_SETSEL, 0, -1);
        SendMessageW(notes->EditHwnd(), EM_REPLACESEL, TRUE, (LPARAM)L"Guion: 1) saludo 2) demo \u00f1 \u20ac");
        Pump(200);
        grab();
        RECT nm = toMon(inZone);
        double notesExcl = notGray(nm);
        BOOL na = SetWindowDisplayAffinity(notes->Hwnd(), WDA_NONE);
        RedrawWindow(notes->Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        Pump(100);
        if (!na) Line("  WDA_NONE falló en las notas: %lu", GetLastError());
        grab();
        double notesCtrl = notGray(nm);
        SetWindowDisplayAffinity(notes->Hwnd(), WDA_EXCLUDEFROMCAPTURE);
        Check(notesExcl < 1, "Las notas privadas no aparecen en la captura", "%.1f %%", notesExcl);
        Check(notesCtrl > 50, "Control: sin la exclusión, las notas sí aparecen", "%.1f %%", notesCtrl);
        g_app.ToggleNotes();  // otra vez: a leer
        Pump(150);
        POINT mid = {(inZone.left + inZone.right) / 2, (inZone.top + inZone.bottom) / 2};
        Check(!notes->Editing() && notes->Visible() && WindowFromPoint(mid) != notes->Hwnd(),
              "Leyendo, los clics atraviesan las notas");
        std::string saved;
        ReadFileUtf8(notesFile, &saved);
        Check(FromUtf8(saved) == L"Guion: 1) saludo 2) demo \u00f1 \u20ac", "Las notas se guardan al dejar de escribir");
        Check(GetForegroundWindow() == fgBefore || !fgBefore, "Al dejar de escribir, el foco vuelve a donde estaba");
        g_app.NotesClosed();
        Pump(100);
    }
    Check(!g_app.NotesVisible() && ActiveTimers() == 0, "Cerrar las notas no deja temporizadores", "%d", ActiveTimers());

    // 22. Vista del espectador: privada, reducida a 720p y sin verse a sí misma.
    MoveMouse(center);
    Pump(100);
    // Mientras la prueba duplica el monitor, la vista no puede (una vez por monitor y proceso) y usa GDI.
    g_app.ToggleViewer();
    Pump(300);
    Viewer* viewer = g_app.GetViewer();
    Check(viewer && !viewer->UsesDuplication(), "Si no puede duplicar la pantalla, la vista usa GDI");
    Check(viewer && viewer->Visible(), "Se abre la vista del espectador");
    if (viewer) {
        int vw = 0, vh = 0;
        const uint32_t* vpx = viewer->Pixels(&vw, &vh);
        Check((vh == 720 && std::abs(vw - (int)std::lround(mw * 720.0 / mh)) <= 1) || vw == 1280,
              "La imagen es de 720p con la forma del monitor", "%dx%d", vw, vh);
        RECT vr;
        GetWindowRect(viewer->Hwnd(), &vr);
        int ww = vr.right - vr.left, wh = vr.bottom - vr.top;
        RECT place = {mr.left + (LONG)cx - ww / 2, mr.top + (LONG)cy - wh / 2, mr.left + (LONG)cx + ww / 2, mr.top + (LONG)cy + wh / 2};
        SetWindowPos(viewer->Hwnd(), nullptr, place.left, place.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Pump(400);
        viewer->CaptureNow();
        vpx = viewer->Pixels(&vw, &vh);
        uint32_t mid = vpx ? vpx[(size_t)(vh / 2) * vw + vw / 2] : 0;
        Check(vpx && Near(mid, kGray, 14), "No se ve a sí misma: en su sitio enseña el fondo", "%s", Hex(mid));
        grab();
        RECT vm = toMon(place);
        double viewExcl = notGray(vm);
        BOOL va = SetWindowDisplayAffinity(viewer->Hwnd(), WDA_NONE);
        RedrawWindow(viewer->Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        Pump(250);
        if (!va) Line("  WDA_NONE falló en la vista: %lu", GetLastError());
        grab();
        double viewCtrl = notGray(vm);
        SetWindowDisplayAffinity(viewer->Hwnd(), WDA_EXCLUDEFROMCAPTURE);
        Check(viewExcl < 1, "La vista del espectador no aparece en la captura", "%.1f %%", viewExcl);
        Check(viewCtrl > 5, "Control: sin la exclusión, la vista sí aparece", "%.1f %%", viewCtrl);
        // Lo que se dibuja sale reducido en la vista.
        g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({cx - 500, cy - 300}, {cx - 300, cy - 300}), 14, 4));
        Pump(250);
        vpx = viewer->Pixels(&vw, &vh);
        float vk = (float)vw / mw;
        uint32_t vs = vpx[(size_t)std::lround((cy - 300) * vk) * vw + (size_t)std::lround((cx - 400) * vk)];
        Check(Near(vs, 0xFFFFD60A, 50), "La vista enseña los trazos, reducidos", "%s", Hex(vs));
        g_app.ClearAll();
        // Con Desktop Duplication (lo normal): la prueba suelta la suya.
        cap.Release();
        bool dupOn = viewer->UseDuplication(true);
        g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({cx - 500, cy - 200}, {cx - 300, cy - 200}), 14, 4));
        Pump(300);
        vpx = viewer->Pixels(&vw, &vh);
        uint32_t vd = vpx[(size_t)std::lround((cy - 200) * vk) * vw + (size_t)std::lround((cx - 400) * vk)];
        uint32_t vg = vpx[(size_t)std::lround((cy + 250) * vk) * vw + (size_t)std::lround((cx - 400) * vk)];
        Check(dupOn && Near(vd, 0xFFFFD60A, 50) && Near(vg, kGray, 8), "Con Desktop Duplication enseña lo mismo, reducido",
              "trazo %s, fondo %s", Hex(vd), Hex(vg));
        g_app.ClearAll();
        // Coste: con la pantalla quieta, y con algo que cambia sin parar (lo peor).
        Pump(300);
        double cpuV0 = CpuMs();
        int f0 = viewer->Frames(), p0 = viewer->Paints();
        Pump(2000);
        double cpuStill = CpuMs() - cpuV0;
        Check(viewer->Frames() == f0 && viewer->Paints() == p0, "Con la pantalla quieta, la vista no reduce ni pinta",
              "%d imágenes, %d pintados en 2 s", viewer->Frames() - f0, viewer->Paints() - p0);
        HWND blink = MakeSecret({mr.left + 40, mr.top + 40, mr.left + 140, mr.top + 140});
        cpuV0 = CpuMs();
        double baseline = 0;
        for (int i = 0; i < 20; ++i) {
            double b0 = CpuMs();
            ShowWindow(blink, i % 2 ? SW_SHOWNOACTIVATE : SW_HIDE);
            baseline += CpuMs() - b0;
            Pump(100);
        }
        double cpuBusy = CpuMs() - cpuV0 - baseline;
        DestroyWindow(blink);
        Line("  CPU de la vista: %.0f ms en 2 s con la pantalla quieta; %.0f ms en 2 s si cambia sin parar (%.1f %% de un núcleo)",
             cpuStill, cpuBusy, cpuBusy / 20);
        Check(cpuStill < 40, "Con la pantalla quieta, la vista casi no gasta", "%.0f ms en 2 s", cpuStill);
        g_app.ToggleViewer();
        Pump(100);
        if (!cap.Init(hmon)) Line("No se puede volver a capturar el monitor");
        viewer = nullptr;
    }
    Check(!g_app.ViewerVisible() && ActiveTimers() == 0, "Cerrar la vista quita su temporizador", "%d", ActiveTimers());

    // 23. Sesiones: guardar, borrar todo y abrir devuelve los mismos píxeles; también la pizarra. PNG.
    Pt ss0 = {cx - 250, cy + 150};
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Arrow, Seg(ss0, ss0 + Pt{300, 0}), 10, 3, 0xFF3DDC5A));
    core::Stroke txt;
    txt.tool = core::Tool::Text;
    txt.text = L"Sesi\u00f3n \"1\"";
    txt.fontSize = 40;
    txt.color = 0xFFFFFFFF;
    txt.border = 3;
    txt.pts = {{cx + 100, cy + 120}};
    g_app.AddStrokeForTest(surface, txt);
    g_app.EnterDraw(hmon);
    g_app.ToggleBoard();
    Pump(50);
    drag(Seg({cx - 50, cy - 100}, {cx + 50, cy - 100}));
    g_app.LeaveSpace();
    g_app.LeaveDraw();
    Pump(150);
    grab();
    std::vector<uint32_t> beforeSave;
    for (int y = (int)cy + 80; y < (int)cy + 200; y += 2)
        for (int x = (int)cx - 300; x < (int)cx + 400; x += 2) beforeSave.push_back(cap.Px(x, y));
    std::wstring sessionFile = testDir + L"\\sesion.json";
    bool savedOk = g_app.SaveSessionTo(sessionFile);
    size_t boardBefore = g_app.BoardScene().Strokes().size();
    g_app.ClearAll();
    Pump(100);
    int skippedN = -1;
    bool openOk = g_app.OpenSessionFrom(sessionFile, &skippedN);
    Pump(150);
    grab();
    std::vector<uint32_t> afterOpen;
    for (int y = (int)cy + 80; y < (int)cy + 200; y += 2)
        for (int x = (int)cx - 300; x < (int)cx + 400; x += 2) afterOpen.push_back(cap.Px(x, y));
    long diff = 0;
    for (size_t i = 0; i < beforeSave.size() && i < afterOpen.size(); ++i) diff += !Near(beforeSave[i], afterOpen[i], 3);
    Check(savedOk && openOk && skippedN == 0, "Guardar y abrir una sesión");
    Check(diff == 0 && g_app.Scene().Strokes().size() == 2, "Abrir devuelve los mismos píxeles", "%ld distintos", diff);
    Check(g_app.BoardScene().Strokes().size() == boardBefore && boardBefore >= 1, "La sesión guarda también la pizarra",
          "%zu trazos", g_app.BoardScene().Strokes().size());
    g_app.Undo();  // abrir se deshace de una vez
    Pump(50);
    Check(g_app.Scene().Strokes().empty(), "Abrir una sesión se deshace de una vez");
    std::string bad = "{\"formato\":\"pizarra-sesion\",\"version\":1,\"monitores\":[";
    WriteFileUtf8(testDir + L"\\danada.json", bad);
    Check(!g_app.OpenSessionFrom(testDir + L"\\danada.json") && g_app.Scene().Strokes().empty(),
          "Un archivo dañado se rechaza sin tocar nada");
    g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({cx - 100, cy}, {cx + 100, cy}), 12, 4));
    std::wstring pngFile = testDir + L"\\imagen.png";
    bool pngOk = g_app.SavePngTo(pngFile);
    std::string png;
    ReadFileUtf8(pngFile, &png);
    Check(pngOk && png.size() > 1000 && png.compare(1, 3, "PNG") == 0, "Guardar como PNG", "%zu KB", png.size() / 1024);
    g_app.ClearAll();
    DeleteFileW(sessionFile.c_str());
    DeleteFileW((testDir + L"\\danada.json").c_str());
    DeleteFileW(pngFile.c_str());
    DeleteFileW(notesFile.c_str());
    RemoveDirectoryW(testDir.c_str());
    DestroyWindow(full);
    MoveMouse(cursor0);
    Pump(200);

    // 24. Menú «Más»: privado, con las filas de la fase 3 que responden donde se dibujan.
    {
        HWND gray = MakeBackground(mr);
        bar = g_app.GetBar();
        bar->PlaceOnMonitor(hmon);
        bar->Show(true);
        Pump(100);
        RECT bb4 = bar->Bounds();
        RECT anchor = {bb4.right - 60, bb4.top, bb4.right - 20, bb4.bottom};
        bar->menu.Open(anchor, bar->Scale());
        Pump(200);
        Menu& menu = bar->menu;
        RECT mrc = menu.Bounds();
        auto click = [&](Cmd c, UINT msg = WM_LBUTTONUP) {
            POINT p = menu.ItemCenter(c);
            ScreenToClient(menu.Hwnd(), &p);
            SendMessageW(menu.Hwnd(), msg, 0, MAKELPARAM(p.x, p.y));
            PumpNow();
        };
        grab();
        RECT mm = toMon(mrc);
        double menuExcl = notGray(mm);
        SetWindowDisplayAffinity(menu.Hwnd(), WDA_NONE);
        MoveMouse(menu.ItemCenter(Cmd::MenuZoom));  // el ratón de verdad encima: el pie explica la opción
        Pump(200);
        grab();
        double menuCtrl = notGray(mm);
        if (!reportPath.empty()) {  // imagen del menú para revisarlo a ojo
            int w = mm.right - mm.left, h = mm.bottom - mm.top;
            std::vector<uint32_t> shot((size_t)w * h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) shot[(size_t)y * w + x] = cap.Px(mm.left + x, mm.top + y) | 0xFF000000;
            std::vector<uint8_t> png;
            std::wstring dir = reportPath.substr(0, reportPath.find_last_of(L"\\/") + 1);
            if (EncodePng(shot.data(), w, h, &png))
                WriteFileUtf8(dir + L"menu_mas.png", std::string(png.begin(), png.end()));
        }
        SetWindowDisplayAffinity(menu.Hwnd(), WDA_EXCLUDEFROMCAPTURE);
        Check(menu.Visible() && menuExcl < 1, "El menú «Más» no aparece en la captura", "%.1f %%", menuExcl);
        Check(menuCtrl > 50, "Control: sin la exclusión, el menú sí aparece", "%.1f %%", menuCtrl);
        click(Cmd::MenuBoardLight);
        bool light = g_app.GetBoardStyle() == BoardStyle::Light && menu.Visible();
        click(Cmd::MenuBoardGrid);
        bool grid = g_app.BoardGrid() && menu.Visible();
        click(Cmd::MenuBoardGrid);
        click(Cmd::MenuBoardDark);
        Check(light && grid && g_app.GetBoardStyle() == BoardStyle::Dark && !g_app.BoardGrid(),
              "«Más»: fondo y cuadrícula de la pizarra se eligen sin cerrar el menú");
        click(Cmd::MenuClock3);
        Pump(50);
        Check(g_app.CountdownOn() && !menu.Visible(), "«Más»: un botón de la cuenta atrás la empieza y cierra el menú");
        bar->menu.Open(anchor, bar->Scale());
        Pump(100);
        POINT stopAt = menu.ItemCenter(Cmd::MenuClockStop);
        Check(stopAt.x != mrc.left || stopAt.y != mrc.top, "Con la cuenta en marcha, «Más» ofrece «Parar»");
        click(Cmd::MenuClockStop);
        Pump(50);
        Check(!g_app.CountdownOn(), "«Parar» la detiene");
        bar->menu.Open(anchor, bar->Scale());
        Pump(100);
        click(Cmd::MenuBoard);
        Pump(200);
        Check(g_app.OnBoard() && !menu.Visible(), "«Más»: «Pizarra» la abre");
        g_app.LeaveSpace();
        g_app.LeaveDraw();
        MoveMouse(cursor0);
        DestroyWindow(gray);
        Pump(300);
    }

    // 26. Ventana espejo: la ventana elegida con sus anotaciones; la censura tapa también en el espejo.
    {
        HWND gray = MakeBackground(mr);
        const int sx = 100, sy = 150;  // origen en coordenadas del monitor, 600 x 400
        HWND src = MakeSource({mr.left + sx, mr.top + sy, mr.left + sx + 600, mr.top + sy + 400});
        Pump(200);
        g_app.SetColor(0, false);
        g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Pen, Seg({sx + 50.f, sy + 300.f}, {sx + 350.f, sy + 300.f}), 12, 4));
        g_app.AddStrokeForTest(surface, MakeStroke(core::Tool::Censor, {{sx + 340.f, sy + 40.f}, {sx + 560.f, sy + 180.f}}, 0, 0,
                                                   0xFF000000));
        double memM0 = privateMb();
        // Elegirla con un clic: el clic no llega a la ventana y se vuelve al modo ratón. Se entra a elegir en el
        // monitor del cursor, como con el botón de «Más».
        g_app.LeaveDraw();
        MoveMouse({mr.left + (LONG)cx, mr.top + (LONG)cy + 300});
        Pump(100);
        g_app.ToggleMirror();
        bool picking = g_app.MirrorPicking() && g_app.Drawing();
        cv = canvas();
        if (cv) {
            g_app.PointerHover(cv, {sx + 200.f, sy + 100.f});
            g_app.PointerDown(cv, {sx + 200.f, sy + 100.f});
            g_app.PointerUp(cv);
        }
        Pump(300);
        Mirror* mir = g_app.GetMirror();
        Check(picking && mir && mir->Source() == src && g_app.MirrorVisible() && !g_app.Drawing(),
              "Espejo: se elige la ventana con un clic y se vuelve al ratón", "eligiendo %d, espejo %d, dibujo %d, pizarra %d, lienzo %d",
              picking, mir != nullptr, g_app.Drawing(), g_app.OnBoard(), cv != nullptr);
        if (mir) {
            SetWindowPos(mir->Hwnd(), HWND_TOPMOST, mr.left + 900, mr.top + 150, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            mir->SetClientSize(600, 400);
            Pump(400);
            POINT o = {0, 0};
            ClientToScreen(mir->Hwnd(), &o);
            const float ox = (float)(o.x - mr.left), oy = (float)(o.y - mr.top);
            RECT d = mir->Dest();
            Check(d.left == 0 && d.top == 0 && d.right == 600 && d.bottom == 400 && std::fabs(mir->Scale() - 1) < 0.001f,
                  "El espejo encaja la ventana a 1:1", "%ld,%ld-%ld,%ld a %.3f", d.left, d.top, d.right, d.bottom, mir->Scale());
            grab();
            uint32_t sBar = px(sx + 30.f, sy + 50.f), mBar = px(ox + 30, oy + 50);
            Check(Near(mBar, sBar, 10) && Near(mBar, kBars[0], 20), "El espejo enseña la ventana (miniatura de DWM)",
                  "origen %s, espejo %s", Hex(sBar), Hex(mBar));
            uint32_t mPen = px(ox + 200, oy + 300);
            Check(Near(mPen, 0xFFFFD60A, 30), "El espejo lleva las anotaciones encima", "%s", Hex(mPen));
            RECT mirrorArea = {(LONG)ox, (LONG)oy, (LONG)ox + 720, (LONG)oy + 480};
            auto leakIn = [&](RECT r) {  // píxeles del secreto (blanco, negro) en una zona del monitor
                long n = 0;
                for (int y = std::max(0L, r.top); y < std::min((LONG)mh, r.bottom); y += 2)
                    for (int x = std::max(0L, r.left); x < std::min((LONG)mw, r.right); x += 2) {
                        uint32_t p = cap.Px(x, y);
                        n += (R(p) > 245 && G(p) > 245 && B(p) > 245) || (R(p) < 10 && G(p) < 10 && B(p) < 10);
                    }
                return n;
            };
            int coverM = countNear({ox + 350, oy + 50, ox + 550, oy + 170}, kCensorBase, 4) +
                         countNear({ox + 350, oy + 50, ox + 550, oy + 170}, kCensorStripe, 4);
            Check(coverM >= 200 * 120 - 10 && leakIn(mirrorArea) == 0, "La censura tapa el secreto también en el espejo",
                  "%d de %d píxeles de censura", coverM, 200 * 120);
            // Cambiar el tamaño del espejo, fotograma a fotograma: nunca asoma el secreto.
            long mf = 0, mbad = 0, mworst = 0;
            auto mirrorFrame = [&] {
                long n = leakIn(mirrorArea);
                ++mf;
                if (n) ++mbad;
                mworst = std::max(mworst, n);
            };
            auto watchMirror = [&](DWORD ms, const std::function<void()>& action) {
                bool done = false;
                cap.Grab(ms, [&] {
                    if (!done) {
                        done = true;
                        action();
                    }
                    PumpNow();
                }, mirrorFrame);
            };
            const int sizes[][2] = {{500, 330}, {700, 470}, {450, 300}, {660, 380}, {600, 400}};
            for (auto& sz : sizes) watchMirror(250, [&] { mir->SetClientSize(sz[0], sz[1]); });
            Check(mf > 5 && mbad == 0, "Al cambiar el tamaño del espejo la censura tapa en todos los fotogramas",
                  "%ld fotogramas, %ld con fugas (máx. %ld)", mf, mbad, mworst);
            // Sigue a la ventana: la anotación se queda en la pantalla y en el espejo se desplaza igual.
            SetWindowPos(src, nullptr, mr.left + sx + 40, mr.top + sy + 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            Pump(300);
            grab();
            uint32_t fBar = px(ox + 30, oy + 50), fPen = px(ox + 160, oy + 280);
            Check(Near(fBar, px(sx + 70.f, sy + 70.f), 10) && Near(fPen, 0xFFFFD60A, 30), "El espejo sigue a la ventana cuando se mueve",
                  "ventana %s, trazo %s", Hex(fBar), Hex(fPen));
            SetWindowPos(src, nullptr, mr.left + sx, mr.top + sy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            Pump(300);
            // Minimizada: el espejo lo dice y no enseña nada de ella.
            ShowWindow(src, SW_MINIMIZE);
            Pump(500);
            grab();
            uint32_t minPx = px(ox + 30, oy + 50);
            Check(!Near(minPx, kBars[0], 30) && leakIn(mirrorArea) == 0, "Con la ventana minimizada el espejo no la enseña",
                  "%s", Hex(minPx));
            ShowWindow(src, SW_SHOWNOACTIVATE);
            Pump(500);
            grab();
            Check(Near(px(ox + 30, oy + 50), kBars[0], 20), "Al volver, el espejo la enseña otra vez");
            // Así la vería un programa que captura la ventana con PrintWindow (solo informativo).
            {
                RECT wr;
                GetWindowRect(mir->Hwnd(), &wr);
                int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof bi.bmiHeader, ww, -wh, 1, 32};
                HDC scr = GetDC(nullptr), mem = CreateCompatibleDC(scr);
                uint32_t* bits = nullptr;
                HBITMAP dib = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
                HGDIOBJ old = SelectObject(mem, dib);
                BOOL ok = PrintWindow(mir->Hwnd(), mem, 2 /* PW_RENDERFULLCONTENT */);
                GdiFlush();
                int cx0 = o.x - wr.left, cy0 = o.y - wr.top;
                uint32_t pb = bits[(size_t)(cy0 + 50) * ww + cx0 + 30], pp = bits[(size_t)(cy0 + 300) * ww + cx0 + 200];
                Line("  PrintWindow del espejo (%s): ventana %s (%s), anotaciones %s (%s)", ok ? "sí" : "falló",
                     Near(pb, kBars[0], 20) ? "sí" : "no", Hex(pb), Near(pp, 0xFFFFD60A, 30) ? "sí" : "no", Hex(pp));
                SelectObject(mem, old);
                DeleteObject(dib);
                DeleteDC(mem);
                ReleaseDC(nullptr, scr);
            }
            // Se rehacen los gráficos: el espejo vuelve a tener sus anotaciones y la censura no deja ver nada.
            mf = mbad = 0;
            watchMirror(1200, [&] { g_deviceLost = true; });
            bar = g_app.GetBar();
            grab();
            Check(mbad == 0 && Near(px(ox + 200, oy + 300), 0xFFFFD60A, 30) && g_app.MirrorVisible(),
                  "Tras rehacer los gráficos el espejo sigue con sus anotaciones, sin fugas", "%ld fotogramas, %ld con fugas", mf,
                  mbad);
            Line("  memoria privada: %.1f MB antes del espejo, %.1f con él", memM0, privateMb());
        }
        // Al cerrar la ventana de origen se cierra el espejo y no deja nada.
        DestroyWindow(src);
        Pump(400);
        Check(!g_app.MirrorVisible() && !g_app.GetMirror(), "Al cerrarse la ventana, el espejo se cierra");
        if (g_app.GetBar() && g_app.GetBar()->toast.Hwnd()) SendMessageW(g_app.GetBar()->toast.Hwnd(), WM_LBUTTONUP, 0, 0);
        Pump(100);
        Check(ActiveTimers() == 0, "El espejo no deja temporizadores", "%d", ActiveTimers());
        g_app.ClearAll();
        g_app.ConfirmClearCensors(true);
        bar = g_app.GetBar();
        bar->confirm.Close();
        DestroyWindow(gray);
        Pump(300);
        Check(g_app.CanvasCount() == 0, "Sin espejo ni anotaciones no queda lienzo", "%d", g_app.CanvasCount());
    }

    // 27. Resaltar clics y cursor: aros que se apagan solos (DWM) y un halo que sigue al ratón en modo ratón.
    {
        HWND gray = MakeBackground(mr);
        const float k = mh / 720.f;
        auto click = [&](POINT p, bool right) {
            MoveMouse(p);
            Pump(30);
            INPUT in[2] = {};
            in[0].type = in[1].type = INPUT_MOUSE;
            in[0].mi.dwFlags = right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
            in[1].mi.dwFlags = right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
            SendInput(2, in, sizeof in[0]);
        };
        auto around = [&](POINT p, float r) {  // rectángulo del monitor alrededor de un punto de la pantalla
            return Box{p.x - mr.left - r, p.y - mr.top - r, p.x - mr.left + r, p.y - mr.top + r};
        };
        g_app.SetClickRings(true);
        Check(g_app.ClickRings() && g_app.RawInputActive() && !g_app.Drawing(), "Resaltar clics: escucha solo el ratón");
        POINT a = {mr.left + (LONG)(cx - 200), mr.top + (LONG)cy}, b = {mr.left + (LONG)(cx + 200), mr.top + (LONG)cy};
        click(a, false);
        Pump(20);
        cap.Grab(90, PumpNow);
        int amber = countNear(around(a, 32 * k), 0xFFFFB300, 50);
        click(b, true);
        Pump(20);
        cap.Grab(90, PumpNow);
        int blue = countNear(around(b, 32 * k), 0xFF2F9BFF, 50), blueAtLeft = countNear(around(a, 32 * k), 0xFF2F9BFF, 50);
        Check(amber > 20, "Clic izquierdo: aro ámbar donde se hace clic", "%d píxeles", amber);
        Check(blue > 20 && blueAtLeft == 0, "Clic derecho: aro azul", "%d píxeles", blue);
        Pump(700);
        Counters rc = g_counters;
        Pump(400);
        grab();
        RECT ra = {(LONG)(a.x - mr.left - 40 * k), (LONG)(a.y - mr.top - 40 * k), (LONG)(a.x - mr.left + 40 * k), (LONG)(a.y - mr.top + 40 * k)};
        RECT rb = {(LONG)(b.x - mr.left - 40 * k), (LONG)(b.y - mr.top - 40 * k), (LONG)(b.x - mr.left + 40 * k), (LONG)(b.y - mr.top + 40 * k)};
        Check(notGray(ra) < 1 && notGray(rb) < 1 && ActiveTimers() == 0 && g_counters.commits == rc.commits &&
                  g_counters.draws == rc.draws,
              "Los aros se apagan solos, sin temporizadores ni pintados", "%.1f %% y %.1f %%, %d temporizadores, %ld commits",
              notGray(ra), notGray(rb), ActiveTimers(), g_counters.commits - rc.commits);
        // En modo dibujo el clic dibuja: no hay aro.
        g_app.EnterDraw(hmon);
        Pump(100);
        Counters dc0 = g_counters;  // sin clic de verdad (dibujaría): se llama como lo haría la entrada en bruto
        g_app.ClickRingForTest(false);
        Check(g_app.Drawing() && g_counters.commits == dc0.commits, "En modo dibujo no hay aros");
        g_app.LeaveDraw();
        Pump(100);
        g_app.SetClickRings(false);
        Pump(100);
        Check(!g_app.RawInputActive() && g_app.CanvasCount() == 0, "Al apagarlo no queda lienzo ni entrada en bruto", "%d",
              g_app.CanvasCount());
        // Halo: sigue al cursor, no está en modo dibujo y se va al apagarlo.
        auto haloAt = [&](POINT p) {  // a la izquierda del cursor (la flecha va hacia abajo a la derecha)
            uint32_t c = px((float)(p.x - mr.left) - 18 * k, (float)(p.y - mr.top));
            return R(c) > G(c) + 4 && G(c) > B(c) + 20;
        };
        MoveMouse(a);
        Pump(50);
        g_app.SetHalo(true);
        Pump(100);
        grab();
        bool atA = haloAt(a);
        for (int i = 1; i <= 10; ++i) {
            MoveMouse({a.x + i * 40, a.y});
            Pump(15);
        }
        Pump(100);
        grab();
        Check(atA && haloAt(b) && !haloAt(a) && g_app.RawInputActive(), "El halo sigue al cursor");
        Counters hc = g_counters;
        Pump(400);
        Check(g_counters.commits == hc.commits && g_counters.draws == hc.draws && ActiveTimers() == 0,
              "Con el ratón quieto, el halo no pinta ni deja temporizadores");
        g_app.EnterDraw(hmon);
        Pump(150);
        grab();
        bool noHaloDrawing = !haloAt(b);
        g_app.LeaveDraw();
        Pump(150);
        grab();
        Check(noHaloDrawing && haloAt(b), "En modo dibujo el halo se va y vuelve al salir");
        g_app.SetHalo(false);
        Pump(150);
        grab();
        Check(!haloAt(b) && !g_app.RawInputActive() && g_app.CanvasCount() == 0,
              "Al apagar el halo no queda lienzo ni entrada en bruto", "%d", g_app.CanvasCount());
        MoveMouse(cursor0);
        DestroyWindow(gray);
        Pump(200);
    }

    // 28. Mostrar atajos: la combinación sale abajo y se apaga sola; letras, Mayús y AltGr no enseñan nada.
    {
        HWND gray = MakeBackground(mr);
        Pump(100);
        g_app.SetShowKeys(true);
        Check(g_app.ShowKeys() && g_app.RawKeyboardActive(), "Mostrar atajos: escucha el teclado solo mientras está puesto");
        g_app.EnterDraw(hmon);  // las teclas de prueba van al lienzo, nunca a otro programa
        Pump(150);
        cv = canvas();
        bool safe = cv && GetForegroundWindow() == cv->Hwnd();
        Check(safe, "Las teclas de prueba van al lienzo");
        auto keys = [&](std::initializer_list<WORD> vks) {  // pulsa en orden y suelta al revés
            std::vector<INPUT> in;
            for (WORD vk : vks) {
                INPUT i{};
                i.type = INPUT_KEYBOARD;
                i.ki.wVk = vk;
                if (vk == VK_RMENU) i.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
                in.push_back(i);
            }
            for (auto it = vks.end(); it != vks.begin();) {
                WORD vk = *--it;
                INPUT i{};
                i.type = INPUT_KEYBOARD;
                i.ki.wVk = vk;
                i.ki.dwFlags = KEYEVENTF_KEYUP | (vk == VK_RMENU ? KEYEVENTF_EXTENDEDKEY : 0);
                in.push_back(i);
            }
            SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
        };
        // Zona de la burbuja: abajo en el centro del área de trabajo.
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(hmon, &mi);
        const float k = mh / 720.f;
        RECT bubble = {(LONG)(mw / 2 - 260 * k), (LONG)(mi.rcWork.bottom - mr.top - 110 * k), (LONG)(mw / 2 + 260 * k),
                       (LONG)(mi.rcWork.bottom - mr.top - 20 * k)};
        auto bubbleDark = [&] {  // % de píxeles del fondo oscuro de la burbuja
            long n = 0, t = 0;
            for (int y = bubble.top; y < bubble.bottom; y += 2)
                for (int x = bubble.left; x < bubble.right; x += 2, ++t) {
                    uint32_t p = cap.Px(x, y);
                    n += R(p) < 50 && G(p) < 50 && B(p) < 50;
                }
            return 100.0 * n / std::max(1L, t);
        };
        grab();
        double before = bubbleDark();
        if (safe) keys({VK_CONTROL, VK_SHIFT, 'K'});
        Pump(150);
        grab();
        double shown = bubbleDark();
        if (!reportPath.empty()) {  // imagen de la burbuja para revisarla a ojo
            int w = bubble.right - bubble.left, h = bubble.bottom - bubble.top;
            std::vector<uint32_t> shot((size_t)w * h);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) shot[(size_t)y * w + x] = cap.Px(bubble.left + x, bubble.top + y) | 0xFF000000;
            std::vector<uint8_t> png;
            std::wstring dir = reportPath.substr(0, reportPath.find_last_of(L"\\/") + 1);
            if (EncodePng(shot.data(), w, h, &png)) WriteFileUtf8(dir + L"atajo.png", std::string(png.begin(), png.end()));
        }
        Check(safe && shown > before + 5 && g_app.KeysSurface() == surface, "Ctrl+Mayús+K: sale la burbuja abajo",
              "%.1f %% -> %.1f %%", before, shown);
        Pump(1800);
        Counters kc = g_counters;
        Pump(300);
        grab();
        Check(bubbleDark() <= before + 0.5 && ActiveTimers() == 0 && g_counters.commits == kc.commits,
              "La burbuja se apaga sola, sin temporizadores", "%.1f %%, %d temporizadores", bubbleDark(), ActiveTimers());
        // Nada de texto normal: una letra, Mayús + letra y AltGr (Ctrl + Alt derecho) no enseñan nada.
        auto nothing = [&](std::initializer_list<WORD> vks, const char* what) {
            Counters c0 = g_counters;
            if (safe) keys(vks);
            Pump(150);
            grab();
            Check(safe && g_counters.commits == c0.commits && bubbleDark() <= before + 0.5, what, "%.1f %%", bubbleDark());
        };
        nothing({'J'}, "Una letra sola no se enseña");
        nothing({VK_SHIFT, 'J'}, "Mayús + letra no se enseña");
        nothing({VK_CONTROL, VK_RMENU, 'J'}, "AltGr + letra no se enseña");
        nothing({VK_CONTROL}, "Solo Ctrl no se enseña");
        g_app.LeaveDraw();
        Pump(100);
        g_app.SetShowKeys(false);
        Pump(150);
        Check(!g_app.RawKeyboardActive() && g_app.CanvasCount() == 0, "Al apagarlo no queda teclado ni lienzo", "%d",
              g_app.CanvasCount());
        DestroyWindow(gray);
        Pump(200);
    }

    // 29. Presión del lápiz: apretando cada vez más, el trazo es cada vez más grueso. La presión entra por donde la
    // deja el lienzo al leer el lápiz (en esta máquina, un lápiz sintético no llega a las ventanas).
    {
        HWND gray = MakeBackground(mr);
        Pump(100);
        g_app.SetTool(core::Tool::Pen, false);
        g_app.SetColor(0, false);
        g_app.EnterDraw(hmon);
        Pump(150);
        cv = canvas();
        const float y = cy + 120, x0 = cx - 300, x1 = cx + 300;
        size_t before = g_app.Scene().Strokes().size();
        if (cv) {
            g_app.PointerDown(cv, {x0, y}, 0.05f);
            for (int i = 1; i <= 60; i += 3) {  // de tres en tres, como llega el historial de un lápiz rápido
                std::vector<Pt> pts;
                std::vector<float> pr;
                for (int k = i; k < i + 3; ++k) {
                    pts.push_back({x0 + (x1 - x0) * k / 60, y});
                    pr.push_back(0.05f + 0.95f * k / 62);
                }
                g_app.PointerMove(cv, pts, &pr);
                Pump(8);
            }
            g_app.PointerUp(cv);
        }
        Pump(150);
        const auto& all = g_app.Scene().Strokes();
        bool stored = all.size() == before + 1 && core::HasPressure(all.back());
        Check(stored, "El trazo del lápiz guarda la presión de cada punto", "%zu presiones",
              all.size() > before ? all.back().pressure.size() : 0);
        grab();
        auto thick = [&](float x) {  // píxeles no grises en la columna x, alrededor de la recta
            int n = 0;
            for (int yy = (int)y - 40; yy <= (int)y + 40; ++yy) n += !Near(cap.Px((int)x, yy), kGray, 12);
            return n;
        };
        int thin = thick(x0 + 60), wide = thick(x1 - 60);
        // El borde de contraste suma lo mismo en los dos extremos: se mira la diferencia, no la proporción.
        Check(stored && wide >= thin + 4 && thin > 2, "Apretando más, el trazo es más grueso", "%d px al principio, %d al final", thin,
              wide);
        // Con el ratón (sin presión), el mismo trazo es de grosor fijo.
        if (cv) {
            g_app.PointerDown(cv, {x0, y + 60});
            for (int i = 1; i <= 60; i += 3) {
                g_app.PointerMove(cv, {{x0 + (x1 - x0) * i / 60, y + 60}});
                Pump(8);
            }
            g_app.PointerUp(cv);
        }
        Pump(150);
        grab();
        auto thickAt = [&](float x, float yc) {
            int n = 0;
            for (int yy = (int)yc - 25; yy <= (int)yc + 25; ++yy) n += !Near(cap.Px((int)x, yy), kGray, 12);
            return n;
        };
        int m0 = thickAt(x0 + 60, y + 60), m1 = thickAt(x1 - 60, y + 60);
        Check(!core::HasPressure(g_app.Scene().Strokes().back()) && std::abs(m0 - m1) <= 1 && m0 > 2,
              "Sin presión (ratón), el grosor es fijo", "%d y %d px", m0, m1);
        g_app.LeaveDraw();
        Pump(100);
        g_app.ClearAll();
        Pump(100);
        DestroyWindow(gray);
        Pump(200);
    }

    // 30. Ventana de ajustes: privada, cambia las cosas al momento y vuelve a registrar los atajos.
    {
        HWND gray = MakeBackground(mr);
        MoveMouse({mr.left + (LONG)cx, mr.top + (LONG)cy});  // se abre en el monitor del cursor
        Pump(100);
        HWND fgBefore = GetForegroundWindow();
        g_app.SuspendHotkeys(true);  // al soltarlos se registran, como en la app de verdad (la prueba no lo hace al empezar)
        g_app.SuspendHotkeys(false);
        g_app.OpenSettings();
        Pump(200);
        SettingsWindow* sw = g_app.GetSettingsWindow();
        Check(sw && g_app.SettingsVisible(), "Se abre la ventana de ajustes");
        Check(GetForegroundWindow() == fgBefore, "Abrir los ajustes no roba el foco");
        if (sw) {
            HWND h = sw->Hwnd();
            DWORD aff = 0;
            GetWindowDisplayAffinity(h, &aff);
            Check(aff == WDA_EXCLUDEFROMCAPTURE, "Los ajustes están excluidos de la captura");
            RECT wr;
            GetWindowRect(h, &wr);
            RECT wm = toMon(wr);
            InflateRect(&wm, -6, -6);
            grab();
            double excl = notGray(wm);
            SetWindowDisplayAffinity(h, WDA_NONE);
            sw->Invalidate();
            g_gfx.Commit();
            Pump(150);
            grab();
            double ctrl = notGray(wm);
            {  // para mirarla: build\ajustes.png
                RECT r = toMon(wr);
                int w = r.right - r.left, hh = r.bottom - r.top;
                std::vector<uint32_t> shot((size_t)w * hh);
                for (int y = 0; y < hh; ++y)
                    for (int x = 0; x < w; ++x) shot[(size_t)y * w + x] = cap.Px(r.left + x, r.top + y) | 0xFF000000;
                std::vector<uint8_t> png;
                std::wstring dir = reportPath.substr(0, reportPath.find_last_of(L"\\/") + 1);
                if (EncodePng(shot.data(), w, hh, &png)) WriteFileUtf8(dir + L"ajustes.png", std::string(png.begin(), png.end()));
            }
            SetWindowDisplayAffinity(h, WDA_EXCLUDEFROMCAPTURE);
            Check(excl < 1, "Los ajustes no aparecen en la captura", "%.1f %%", excl);
            Check(ctrl > 50, "Control: sin la exclusión, los ajustes sí aparecen", "%.1f %%", ctrl);
            using K = SettingsWindow::Kind;
            auto click = [&](K k, int i) {
                POINT p = sw->ItemCenter(k, i);
                SendMessageW(h, WM_MOUSEMOVE, 0, MAKELPARAM(p.x, p.y));
                SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y));
                Pump(30);
            };
            // Opciones, aplicadas al momento.
            bool rings = g_app.ClickRings();
            click(K::Option, 0);
            Check(g_app.ClickRings() != rings && g_app.SettingValue("resaltar_clics") == (rings ? "0" : "1"),
                  "Marcar «Resaltar los clics» lo cambia y lo guarda", "%s", g_app.SettingValue("resaltar_clics").c_str());
            click(K::Option, 0);
            Check(g_app.ClickRings() == rings, "Desmarcarlo lo deja como estaba");
            // Idioma.
            click(K::Lang, 1);
            Check(!g_app.Spanish() && wcscmp(Tx(S::SetTitle), L"Settings") == 0 && g_app.SettingValue("idioma") == "en",
                  "Elegir English cambia el idioma al momento");
            click(K::Lang, 0);
            Check(g_app.Spanish() && wcscmp(Tx(S::SetTitle), L"Ajustes") == 0, "Y Español lo devuelve");
            // Paleta: se elige un color y luego el nuevo.
            click(K::Swatch, 2);
            click(K::Preset, 3);
            Check(sw->EditingColor() == 2 && g_app.Palette()[2] == kPresetColors[3] &&
                      g_app.SettingValue("colores").find("#FF3B30") != std::string::npos,
                  "Cambiar un color de la paleta", "%s", g_app.SettingValue("colores").c_str());
            g_app.SetColor(2, false);
            Check(g_app.Color() == kPresetColors[3], "El lápiz pinta con el color nuevo");
            click(K::ResetColors, 0);
            Check(g_app.Palette()[2] == kPalette[2], "«Los de serie» devuelve la paleta");
            g_app.SetColor(0, false);
            // Grosor, tinta temporal y cuenta atrás.
            int w0 = g_app.WidthRef();
            click(K::WidthPlus, 0);
            Check(g_app.WidthRef() == w0 + 1, "El grosor sube con «+»");
            click(K::WidthMinus, 0);
            double wait0 = g_app.InkWait();
            click(K::WaitPlus, 0);
            Check(std::abs(g_app.InkWait() - (wait0 + 0.5)) < 1e-6 && g_app.SettingValue("tinta_segundos") != "",
                  "La espera de la tinta temporal sube medio segundo", "%.1f s", g_app.InkWait());
            click(K::WaitMinus, 0);
            int min0 = g_app.CountdownMinutes();
            click(K::ClockPlus, 0);
            Check(g_app.CountdownMinutes() == min0 + 1, "Los minutos de la cuenta atrás suben");
            click(K::ClockMinus, 0);
            bool auto0 = g_app.Autostart();
            click(K::Autostart, 0);
            Check(g_app.Autostart() != auto0, "«Iniciar con Windows» se marca (en la prueba, sin tocar el registro)");
            click(K::Autostart, 0);
            // Atajos: capturar una combinación, y lo que se rechaza.
            const HotkeyId laser = HotkeyId::Laser;
            core::HotkeySpec cj;
            core::ParseHotkey("Ctrl+Shift+J", &cj);
            const std::string ctrlShiftJ = core::FormatHotkey(cj);
            const std::string laser0 = core::FormatHotkey(g_app.Hotkey(laser));
            click(K::Hotkey, (int)laser);
            Check(sw->Capturing() == (int)laser, "Pulsar un atajo espera la combinación");
            sw->CaptureKey('J', true, false, true, false);
            std::string now = core::FormatHotkey(g_app.Hotkey(laser));
            Check(now == ctrlShiftJ && g_app.HotkeyOk(laser) && g_app.SettingValue("atajo_laser") == now,
                  "Ctrl+Mayús+J pasa a ser el atajo del láser", "%s", now.c_str());
            // Está registrado de verdad: otra ventana ya no puede quedárselo, y el anterior queda libre.
            HWND probe = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
            BOOL newFree = RegisterHotKey(probe, 0xB001, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'J');
            if (newFree) UnregisterHotKey(probe, 0xB001);
            BOOL oldFree = RegisterHotKey(probe, 0xB002, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'L');
            if (oldFree) UnregisterHotKey(probe, 0xB002);
            Check(!newFree && oldFree, "El atajo nuevo se registra y el viejo se suelta");
            // Una combinación que ya es de otro atajo de Pizarra.
            click(K::Hotkey, (int)laser);
            sw->CaptureKey('D', true, true, false, false);
            Check(core::FormatHotkey(g_app.Hotkey(laser)) == ctrlShiftJ && sw->Message().find(L"Modo dibujo") != std::wstring::npos,
                  "No deja repetir la combinación de otro atajo");
            // Una que tiene otro programa: «ocupado», y el anterior sigue funcionando.
            BOOL taken = RegisterHotKey(probe, 0xB003, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F9);
            click(K::Hotkey, (int)laser);
            sw->CaptureKey(VK_F9, true, true, true, false);
            BOOL stillOurs = !RegisterHotKey(probe, 0xB004, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'J');
            if (!stillOurs) UnregisterHotKey(probe, 0xB004);
            Check(taken && core::FormatHotkey(g_app.Hotkey(laser)) == ctrlShiftJ && g_app.HotkeyOk(laser) && stillOurs &&
                      sw->Message().find(Tx(S::SetBusy)) != std::wstring::npos,
                  "Una combinación ocupada se rechaza con «ocupado» y el atajo anterior sigue");
            if (taken) UnregisterHotKey(probe, 0xB003);
            // Sin Ctrl/Alt/Win no vale; Esc cancela; mientras se captura, los atajos no saltan.
            click(K::Hotkey, (int)laser);
            BOOL drawFree = RegisterHotKey(probe, 0xB005, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'D');
            if (drawFree) UnregisterHotKey(probe, 0xB005);
            Check(drawFree, "Mientras se captura, los atajos globales se sueltan");
            sw->CaptureKey('J', false, false, true, false);
            Check(core::FormatHotkey(g_app.Hotkey(laser)) == ctrlShiftJ && sw->Message() == Tx(S::SetInvalid),
                  "Mayús+J no vale como atajo");
            click(K::Hotkey, (int)laser);
            sw->CaptureKey(VK_ESCAPE, false, false, false, false);
            drawFree = RegisterHotKey(probe, 0xB006, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'D');
            if (drawFree) UnregisterHotKey(probe, 0xB006);
            Check(sw->Capturing() == 0 && !drawFree, "Esc cancela y los atajos vuelven");
            // En un teclado español, Ctrl+Alt+E es AltGr+E y escribe «€»: no se ofrece.
            if (PRIMARYLANGID(LOWORD((UINT_PTR)GetKeyboardLayout(0))) == LANG_SPANISH) {
                click(K::Hotkey, (int)laser);
                sw->CaptureKey('E', true, true, false, false);
                Check(core::FormatHotkey(g_app.Hotkey(laser)) == ctrlShiftJ && sw->Message().find(L"€") != std::wstring::npos,
                      "No acepta una combinación que escribe un carácter (AltGr)");
            }
            core::HotkeySpec back;
            core::ParseHotkey(laser0, &back);
            Check(g_app.SetHotkey(laser, back, nullptr) == HotkeyChange::Ok, "Se devuelve el atajo del láser");
            DestroyWindow(probe);
            Check(GetForegroundWindow() != h, "Al acabar, el foco no se queda en los ajustes");
            click(K::Close, 1);
            Pump(100);
            Check(!g_app.SettingsVisible() && !g_app.GetSettingsWindow(), "«Cerrar» cierra la ventana");
        }
        DestroyWindow(gray);
        Pump(200);
    }

    // 31. Cerrar desde fuera: un WM_CLOSE a un lienzo o a la barra no los destruye; se lo pasan a la ventana
    // principal, que cierra la app en orden (eso lo prueba tests\entrada_real.ps1 con taskkill).
    {
        auto closeForwarded = [&](HWND h) {
            MSG msg;
            while (PeekMessageW(&msg, g_app.MainWindow(), WM_CLOSE, WM_CLOSE, PM_REMOVE)) {}
            SendMessageW(h, WM_CLOSE, 0, 0);
            bool posted = PeekMessageW(&msg, g_app.MainWindow(), WM_CLOSE, WM_CLOSE, PM_REMOVE) != 0;  // se retira: la prueba sigue
            return posted && IsWindow(h);
        };
        g_app.EnterDraw(hmon);
        Pump(100);
        Canvas* c = canvas();
        Check(c && closeForwarded(c->Hwnd()), "WM_CLOSE a un lienzo: sigue vivo y avisa a la principal");
        g_app.LeaveDraw();
        Pump(100);
        Bar* b = g_app.GetBar();
        Check(b && closeForwarded(b->Hwnd()), "WM_CLOSE a la barra: sigue viva y avisa a la principal");
        g_app.OpenSettings();
        Pump(100);
        SettingsWindow* sw = g_app.GetSettingsWindow();
        if (sw) SendMessageW(sw->Hwnd(), WM_SYSCOMMAND, SC_CLOSE, 0);
        Pump(100);
        MSG msg;
        Check(sw && !g_app.GetSettingsWindow() && !PeekMessageW(&msg, g_app.MainWindow(), WM_CLOSE, WM_CLOSE, PM_NOREMOVE),
              "Alt+F4 en los ajustes cierra solo los ajustes");
    }

    // 32. Estrés (punto 7 de PROMPT.md): con 500 trazos en pantalla, el trazo en curso sigue al ritmo del monitor.
    // El trazo en curso solo repinta su final, y los terminados están en una textura: su número no debería notarse.
    {
        HWND gray = MakeBackground(mr);
        Pump(100);
        auto privateMb = [] {
            PROCESS_MEMORY_COUNTERS_EX m{};
            m.cb = sizeof m;
            K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&m, sizeof m);
            return m.PrivateUsage / 1048576.0;
        };
        auto nowMs = [] {
            LARGE_INTEGER t, f;
            QueryPerformanceCounter(&t);
            QueryPerformanceFrequency(&f);
            return t.QuadPart * 1000.0 / f.QuadPart;
        };
        DWM_TIMING_INFO ti{};
        ti.cbSize = sizeof ti;
        DwmGetCompositionTimingInfo(nullptr, &ti);
        LARGE_INTEGER qf;
        QueryPerformanceFrequency(&qf);
        const double period = ti.qpcRefreshPeriod ? ti.qpcRefreshPeriod * 1000.0 / qf.QuadPart : 1000.0 / 60;
        Line("  monitor: %dx%d a %.1f Hz (%.2f ms por fotograma)", mw, mh, 1000 / period, period);
        g_app.SetTool(core::Tool::Pen, false);
        // Un trazo en curso de 2 s que cruza la pantalla, con un punto nuevo cada 4 ms (como un ratón rápido).
        struct LiveStats {
            double p50 = 0, p99 = 0, max = 0, fps = 0, finishMs = 0, undoMs = 0;
            int slow = 0, renders = 0;
            long differ = -1, inked = 0;  // píxeles distintos entre el trazo en curso y el terminado, y píxeles de tinta
        };
        auto liveRun = [&](float x0, float x1, float yc, float amp, double ms, bool compare = false) {
            LiveStats r;
            g_app.EnterDraw(hmon);
            Pump(150);
            Canvas* c = canvas();
            if (!c) return r;
            std::vector<double> live;
            g_counters.liveMs = &live;
            g_app.PointerDown(c, {x0, yc});
            double start = nowMs(), elapsed = 0;
            while ((elapsed = nowMs() - start) < ms) {
                float u = (float)(elapsed / ms);
                g_app.PointerMove(c, {{x0 + (x1 - x0) * u, yc + amp * std::sin(u * 18.f)}});
                double until = nowMs() + 4;
                while (nowMs() < until) PumpNow();
            }
            PumpNow();
            g_counters.liveMs = nullptr;
            // El trazo en curso se construye por tramos: tiene que verse igual que el terminado.
            std::vector<uint32_t> during;
            if (compare && grab(300)) {
                during.resize((size_t)mw * mh);
                for (int y = 0; y < mh; ++y)
                    for (int x = 0; x < mw; ++x) during[(size_t)y * mw + x] = cap.Px(x, y);
            }
            double f0 = nowMs();
            g_app.PointerUp(c);  // se suma a la textura de los terminados
            r.finishMs = nowMs() - f0;
            Pump(100);
            if (!during.empty() && grab(300)) {
                r.differ = 0;
                for (int y = 0; y < mh; y += 2)
                    for (int x = 0; x < mw; x += 2) {
                        uint32_t a = during[(size_t)y * mw + x], b = cap.Px(x, y);
                        r.inked += !Near(b, kGray, 12);
                        r.differ += !Near(a, b, 40);
                    }
            }
            double u0 = nowMs();
            g_app.Undo();
            r.undoMs = nowMs() - u0;
            Pump(100);
            g_app.LeaveDraw();
            Pump(100);
            std::sort(live.begin(), live.end());
            auto pct = [&](double q) { return live.empty() ? 0.0 : live[std::min(live.size() - 1, (size_t)(q * live.size()))]; };
            r.p50 = pct(0.5), r.p99 = pct(0.99), r.max = live.empty() ? 0 : live.back();
            r.renders = (int)live.size();
            r.fps = live.size() * 1000.0 / elapsed;
            for (double v : live) r.slow += v > period / 2;
            return r;
        };
        auto show = [&](const char* what, const LiveStats& r) {
            Line("  %s: %d pintados (%.0f por segundo); trabajo por pintado: mediana %.2f ms, p99 %.2f, máx %.2f; %d de más de "
                 "medio fotograma; soltar %.1f ms, deshacer %.1f ms",
                 what, r.renders, r.fps, r.p50, r.p99, r.max, r.slow, r.finishMs, r.undoMs);
        };
        const float bigX0 = mw * 0.1f, bigX1 = mw * 0.9f, bigY = mh * 0.5f, bigAmp = mh * 0.3f;
        LiveStats empty = liveRun(bigX0, bigX1, bigY, bigAmp, 2000, true);
        show("sin trazos, trazo grande", empty);
        Check(empty.inked > 1000 && empty.differ >= 0 && empty.differ < empty.inked / 100,
              "El trazo en curso se ve igual que el terminado", "%ld de %ld píxeles de tinta distintos", empty.differ, empty.inked);
        // Los 500 trazos, repartidos por todo el monitor.
        double mem0 = privateMb();
        uint32_t seed = 12345;
        auto rnd = [&](float a, float b) {
            seed = seed * 1664525u + 1013904223u;
            return a + (b - a) * ((seed >> 8) / 16777216.f);
        };
        const uint32_t colors[] = {0xFFFFD60A, 0xFF00D8FF, 0xFF3DDC5A, 0xFFFF8A00, 0xFFFFFFFF, 0xFFFF3B30};
        double t0 = nowMs();
        size_t points = 0;
        for (int i = 0; i < 500; ++i) {
            float x = rnd(40, mw - 240.f), y = rnd(40, mh - 160.f);
            uint32_t col = colors[i % 6];
            int kind = i % 20;
            core::Stroke st;
            if (kind < 14) {  // lápiz: una onda de 60 a 150 puntos
                std::vector<Pt> pts;
                int n = (int)rnd(60, 150);
                float amp = rnd(10, 50), len = rnd(80, 200), ph = rnd(0, 6.28f);
                for (int k = 0; k < n; ++k) pts.push_back({x + len * k / n, y + amp * std::sin(ph + k * 0.15f)});
                st = MakeStroke(core::Tool::Pen, pts, rnd(4, 14), 3, col);
            } else if (kind < 16) {
                st = MakeStroke(core::Tool::Highlighter, Seg({x, y}, {x + rnd(80, 200), y + rnd(-20, 20)}), 26, 0, col);
            } else if (kind < 18) {
                st = MakeStroke(core::Tool::Arrow, {{x, y}, {x + rnd(60, 200), y + rnd(-80, 80)}}, 8, 3, col);
            } else if (kind == 18) {
                st = MakeStroke(core::Tool::Rect, {{x, y}, {x + rnd(60, 200), y + rnd(40, 120)}}, 6, 3, col);
            } else {
                st = MakeStroke(core::Tool::Ellipse, {{x, y}, {x + rnd(60, 200), y + rnd(40, 120)}}, 6, 3, col);
            }
            points += st.pts.size();
            g_app.AddStrokeForTest(surface, st);
            if (i % 50 == 49) PumpNow();
        }
        Pump(300);
        double addMs = nowMs() - t0;
        double mem500 = privateMb();
        Line("  500 trazos (%zu puntos) puestos en %.0f ms; memoria privada %.1f → %.1f MB", points, addMs, mem0, mem500);
        Check(g_app.Scene().Strokes().size() == 500, "Hay 500 trazos en pantalla");
        LiveStats full = liveRun(bigX0, bigX1, bigY, bigAmp, 2000);
        show("con 500 trazos, trazo grande", full);
        // Uno normal: rodear algo (un trazo corto, de 1 s, en una zona de 300 px).
        LiveStats local = liveRun(mw * 0.45f, mw * 0.45f + 300, mh * 0.4f, 60, 1000);
        show("con 500 trazos, trazo corto", local);
        Pump(500);
        Line("  memoria privada tras los trazos en curso: %.1f MB", privateMb());
        Check(full.fps >= 0.9 * 1000 / period, "Con 500 trazos, el trazo en curso se pinta a la frecuencia del monitor",
              "%.0f pintados por segundo a %.0f Hz", full.fps, 1000 / period);
        Check(full.p99 < period / 2, "Con 500 trazos, pintar el trazo en curso cabe de sobra en un fotograma",
              "p99 %.2f ms de %.2f (sin trazos: %.2f)", full.p99, period, empty.p99);
        Check(local.finishMs < period && local.undoMs < period,
              "Con 500 trazos, soltar y deshacer un trazo corto cabe en un fotograma", "%.1f y %.1f ms", local.finishMs, local.undoMs);
        Check(full.finishMs < 100 && full.undoMs < 100,
              "Con 500 trazos, soltar y deshacer un trazo que cruza la pantalla es instantáneo (< 0,1 s)", "%.1f y %.1f ms",
              full.finishMs, full.undoMs);
        g_app.ClearAll();
        Pump(500);
        double memAfter = privateMb();
        Pump(3000);
        Line("  memoria privada 3 s después de borrar: %.1f MB", privateMb());
        Check(g_app.Scene().Strokes().empty(), "Borrar todo quita los 500 trazos");
        Line("  memoria privada: %.1f MB sin trazos, %.1f con 500, %.1f tras borrarlos (se pueden deshacer)", mem0, mem500, memAfter);
        Check(mem500 - mem0 < 60, "Los 500 trazos, que cubren toda la pantalla, caben en memoria", "+%.1f MB", mem500 - mem0);
        g_app.Undo();  // vuelven, para repintarlos fuera de pantalla
        Pump(200);
        // Peor caso: repintarlo todo (tras perder la gráfica) en un lienzo de 2560×1600, fuera de pantalla.
        {
            Com<ID2D1DeviceContext> dc;
            Com<ID2D1Bitmap1> target, probe;
            const UINT W = 2560, H = 1600;
            bool ok = SUCCEEDED(g_gfx.d2dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()));
            D2D1_BITMAP_PROPERTIES1 tp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
                                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            D2D1_BITMAP_PROPERTIES1 pp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            ok = ok && SUCCEEDED(dc->CreateBitmap({W, H}, nullptr, 0, tp, target.put())) &&
                 SUCCEEDED(dc->CreateBitmap({1, 1}, nullptr, 0, pp, probe.put()));
            double best = 1e9;
            for (int run = 0; ok && run < 3; ++run) {
                double r0 = nowMs();
                dc->SetTarget(target.get());
                dc->BeginDraw();
                dc->Clear(D2D1::ColorF(0, 0, 0, 0));
                dc->SetTransform(D2D1::Matrix3x2F::Scale((float)W / mw, (float)H / mh));
                for (const core::Stroke& st : g_app.Scene().Strokes()) DrawStroke(dc.get(), st);
                ok = SUCCEEDED(dc->EndDraw());
                D2D1_POINT_2U at{0, 0};
                D2D1_RECT_U one{W / 2, H / 2, W / 2 + 1, H / 2 + 1};
                D2D1_MAPPED_RECT mapped;
                ok = ok && SUCCEEDED(probe->CopyFromBitmap(&at, target.get(), &one)) &&
                     SUCCEEDED(probe->Map(D2D1_MAP_OPTIONS_READ, &mapped));  // espera a que la gráfica acabe
                if (ok) probe->Unmap();
                best = std::min(best, nowMs() - r0);
            }
            Check(ok && best < 100, "Repintar los 500 trazos en 2560×1600 (solo tras perder la gráfica) tarda menos de 0,1 s",
                  "%.0f ms", best);
        }
        g_app.ClearAll();
        Pump(300);
        DestroyWindow(gray);
        Pump(200);
    }

    // 10. Reposo: nada se pinta, ningún temporizador, CPU casi nula.
    DestroyWindow(back);
    cap.Release();  // la captura es de la prueba, no de la app
    Pump(500);
    Counters c0 = g_counters;
    double cpu0 = CpuMs();
    Pump(3000);
    double cpu = CpuMs() - cpu0;
    Check(g_counters.commits == c0.commits && g_counters.draws == c0.draws && g_counters.panelDraws == c0.panelDraws,
          "En reposo no se pinta nada", "%ld commits, %ld pintados", g_counters.commits - c0.commits,
          g_counters.draws + g_counters.panelDraws - c0.draws - c0.panelDraws);
    Check(ActiveTimers() == 0, "En reposo no hay temporizadores", "%d activos", ActiveTimers());
    Check(!g_app.RawInputActive(), "En reposo no se escucha el ratón");
    Check(!g_app.RawKeyboardActive(), "En reposo no se escucha el teclado");
    Check(cpu < 30, "CPU en reposo", "%.0f ms en 3 s", cpu);

    Line("%d correctas, %d fallos", g_pass, g_fail);
    if (!reportPath.empty()) WriteFileUtf8(reportPath, g_out);
    return g_fail ? 1 : 0;
}
