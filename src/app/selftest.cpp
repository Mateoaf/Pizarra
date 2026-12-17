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
#include "app/radial.h"
#include "app/render.h"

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
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, r.left,
                             r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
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
    Check(cpu < 30, "CPU en reposo", "%.0f ms en 3 s", cpu);

    Line("%d correctas, %d fallos", g_pass, g_fail);
    if (!reportPath.empty()) WriteFileUtf8(reportPath, g_out);
    return g_fail ? 1 : 0;
}
