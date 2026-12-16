#include "app/selftest.h"

#include "app/common.h"

#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>

#include "app/app.h"
#include "app/bar.h"
#include "app/canvas.h"
#include "app/capture.h"
#include "app/gfx.h"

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

}  // namespace

int RunSelfTest(const std::wstring& reportPath) {
    Line("Pruebas de integración de Pizarra");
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
    RECT zone = {(LONG)(cx - 450), (LONG)(cy - 280), (LONG)(cx + 450), (LONG)(cy + 280)};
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
    Check(cpu < 30, "CPU en reposo", "%.0f ms en 3 s", cpu);

    Line("%d correctas, %d fallos", g_pass, g_fail);
    if (!reportPath.empty()) WriteFileUtf8(reportPath, g_out);
    return g_fail ? 1 : 0;
}
