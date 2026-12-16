// Fase 0 — prototipo desechable. Responde a:
//  [1] ¿Se ve el lienzo transparente (DirectComposition) sobre otros programas?
//  [2] ¿Los clics llegan a otro proceso al alternar estilos, sin parpadeo? (variantes A, B, C)
//  [3] ¿Desktop Duplication captura el trazo y no la barra ni un radial transparente excluidos?
//  [4] ¿Se ve en la captura el zoom de MagSetFullscreenTransform?
//  [5] Memoria, CPU y GPU en reposo y al dibujar.  [6] Memoria con cada gráfica.
//
// Uso:  Spike.exe --auto [--capturas DIR]   pruebas automáticas (máx. 60 s) → informe.txt
//       Spike.exe [--variante A|B|C]         modo manual para Discord → manual.txt
//       Ctrl+Alt+Q cierra al instante en cualquier modo y restaura zoom y clics.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define PSAPI_VERSION 2
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dwrite.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <psapi.h>
#include <pdh.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

using namespace D2D1;

// ---------------------------------------------------------------- utilidades

template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p) { p->Release(); p = nullptr; } }
    T** put() { reset(); return &p; }
    T* get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    template <class U> HRESULT as(Com<U>& out) const { return p->QueryInterface(__uuidof(U), (void**)out.put()); }
};

static FILE* g_log;
static void Log(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    if (g_log) { fputs(b, g_log); fputc('\n', g_log); fflush(g_log); }
}
#define HR(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) { Log("  ERROR %s -> 0x%08lX (línea %d)", #x, (unsigned long)hr_, __LINE__); return false; } } while (0)
static const char* YN(bool b) { return b ? "SÍ" : "NO"; }

// ---------------------------------------------------------------- estado

namespace Lay {  // coordenadas físicas relativas a la esquina del monitor
const RECT diana = {200, 150, 1100, 650};
const RECT block = {250, 200, 550, 260};    // trazo de prueba amarillo del lienzo
const RECT bar = {250, 330, 610, 390};      // barra falsa magenta (privada)
const POINT radial = {700, 230};            // radial falso 200x200, aro verde r=70..90
const int radialSize = 200;
const POINT clickPt = {950, 560};           // sobre Diana, sin nada nuestro encima salvo el lienzo
const POINT seePt = {950, 470};             // aquí el lienzo es transparente: debe verse Diana
const POINT circleC = {450, 530};
const RECT tick = {1150, 200, 1180, 230};   // cuadrito animado para provocar fotogramas
}  // namespace Lay

static std::atomic<bool> g_abort{false};
static std::atomic<bool> g_buttonDown{false};
static std::atomic<bool> g_magActive{false};
static bool g_auto = false;
static HWND g_canvas, g_bar, g_radial, g_diana;
static HANDLE g_dianaProc;
static RECT g_mon;
static HMONITOR g_hmon;
static char g_variant = 'B';
static bool g_mouseMode = true;
static bool g_private = true;
static long g_canvasClicks = 0;
static long g_presents = 0;
static bool g_record = false;
static bool g_drawing = false;
static bool g_dirty = false;
static int g_tick = -1;
static int g_shrink = 0;        // px que se quitan al alto del lienzo (prueba [7])
static bool g_nonRude = false;  // propiedad NonRudeHWND (prueba [7])
static HWND g_prevFg;
static std::vector<std::vector<D2D1_POINT_2F>> g_strokes;
static std::wstring g_outDir;

static const char* Name(HWND h) {
    if (!h) return "ninguna";
    if (h == g_canvas) return "lienzo";
    if (h == g_diana) return "Diana";
    if (h == g_bar) return "barra";
    if (h == g_radial) return "radial";
    return "otra";
}

// ---------------------------------------------------------------- lupa (Magnification.dll)

using MagInit_t = BOOL(WINAPI*)();
using MagSetFS_t = BOOL(WINAPI*)(float, int, int);
using MagGetFS_t = BOOL(WINAPI*)(float*, int*, int*);
static MagInit_t g_magInit, g_magUninit;
static MagSetFS_t g_magSet;
static MagGetFS_t g_magGet;
static bool g_magInited = false;

static bool MagLoad() {
    if (g_magSet) return true;
    HMODULE m = LoadLibraryW(L"Magnification.dll");
    if (!m) { Log("  No se pudo cargar Magnification.dll (err %lu)", GetLastError()); return false; }
    g_magInit = (MagInit_t)GetProcAddress(m, "MagInitialize");
    g_magUninit = (MagInit_t)GetProcAddress(m, "MagUninitialize");
    g_magSet = (MagSetFS_t)GetProcAddress(m, "MagSetFullscreenTransform");
    g_magGet = (MagGetFS_t)GetProcAddress(m, "MagGetFullscreenTransform");
    if (!g_magInit || !g_magSet) { Log("  Magnification.dll no exporta las funciones"); g_magSet = nullptr; return false; }
    if (!g_magInited) {
        BOOL ok = g_magInit();
        Log("  MagInitialize = %d (err %lu)", ok, ok ? 0 : GetLastError());
        g_magInited = ok;
    }
    return g_magInited;
}

static void MagRestore() {
    if (g_magActive.exchange(false) && g_magSet) {
        BOOL ok = g_magSet(1.0f, 0, 0);
        Log("  zoom restaurado a 1.0 = %d", ok);
    }
}

static bool MagZoom(float f, int x, int y) {
    if (!MagLoad()) return false;
    g_magActive = true;
    BOOL ok = g_magSet(f, x, y);
    DWORD e = ok ? 0 : GetLastError();
    float gf = 0; int gx = 0, gy = 0;
    if (g_magGet) g_magGet(&gf, &gx, &gy);
    Log("  MagSetFullscreenTransform(%.1f, %d, %d) = %d (err %lu); MagGet → %.2f, %d, %d", f, x, y, ok, e, gf, gx, gy);
    if (!ok) g_magActive = false;
    return ok;
}

// ---------------------------------------------------------------- salida de emergencia

static void ReleaseButton() {
    if (g_buttonDown.exchange(false)) {
        INPUT in{};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &in, sizeof in);
    }
}

static void EmergencyRestore() {  // se puede llamar desde cualquier hilo
    ReleaseButton();
    MagRestore();
    if (g_canvas) ShowWindowAsync(g_canvas, SW_HIDE);  // un lienzo oculto no recibe clics
}

static DWORD g_mainThread;
static DWORD WINAPI Watchdog(void*) {
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        Sleep(30);
        bool keys = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_MENU) & 0x8000) &&
                    (GetAsyncKeyState('Q') & 0x8000);
        bool late = g_auto && GetTickCount64() - t0 > 60000;
        if (keys || late) {
            if (!g_abort.exchange(true)) Log(keys ? "== Ctrl+Alt+Q: salida de emergencia" : "== 60 s: salida automática");
            EmergencyRestore();
            PostThreadMessageW(g_mainThread, WM_NULL, 0, 0);
            Sleep(1500);  // margen para que el hilo principal cierre limpio
            Log("== cierre forzado");
            ExitProcess(3);
        }
    }
}

static LONG WINAPI OnCrash(EXCEPTION_POINTERS*) {
    EmergencyRestore();
    return EXCEPTION_CONTINUE_SEARCH;
}

// ---------------------------------------------------------------- gráficos

struct Gfx {
    Com<IDXGIAdapter1> adapter;
    Com<ID3D11Device> d3d;
    Com<IDXGIDevice> dxgi;
    Com<IDXGIFactory2> fac;
    Com<ID2D1Factory1> d2f;
    Com<ID2D1Device> d2dev;
    Com<IDCompositionDevice> dcomp;
    Com<IDWriteFactory> dw;
};
static Gfx* g_gfx;

static bool GfxInit(Gfx& g, IDXGIAdapter1* adapter) {
    D3D_FEATURE_LEVEL fl[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    HR(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fl, 4,
                         D3D11_SDK_VERSION, g.d3d.put(), nullptr, nullptr));
    HR(g.d3d.as(g.dxgi));
    Com<IDXGIAdapter> ad;
    HR(g.dxgi->GetAdapter(ad.put()));
    HR(ad.as(g.adapter));
    HR(ad->GetParent(__uuidof(IDXGIFactory2), (void**)g.fac.put()));
    HR(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, (void**)g.d2f.put()));
    HR(g.d2f->CreateDevice(g.dxgi.get(), g.d2dev.put()));
    HR(DCompositionCreateDevice(g.dxgi.get(), __uuidof(IDCompositionDevice), (void**)g.dcomp.put()));
    HR(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)g.dw.put()));
    DXGI_ADAPTER_DESC1 d;
    g.adapter->GetDesc1(&d);
    Log("  Lienzo dibujado con: %ls", d.Description);
    return true;
}

static void LogVram(IDXGIAdapter1* a, const char* label) {
    Com<IDXGIAdapter3> a3;
    if (!a || FAILED(a->QueryInterface(__uuidof(IDXGIAdapter3), (void**)a3.put()))) return;
    DXGI_QUERY_VIDEO_MEMORY_INFO l{}, n{};
    a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &l);
    a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &n);
    Log("  %s: memoria de vídeo del proceso: local %.1f MB, no local %.1f MB", label, l.CurrentUsage / 1048576.0,
        n.CurrentUsage / 1048576.0);
}

// Una ventana dibujada con DirectComposition (lienzo o radial).
struct Surf {
    Com<IDXGISwapChain1> sc;
    Com<ID2D1DeviceContext> dc;
    Com<ID2D1Bitmap1> target;
    Com<IDCompositionTarget> ct;
    Com<IDCompositionVisual> vis;
};

static bool SurfInit(Surf& s, HWND hwnd, int w, int h) {
    Gfx& g = *g_gfx;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = w;
    d.Height = h;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.Scaling = DXGI_SCALING_STRETCH;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    HR(g.fac->CreateSwapChainForComposition(g.d3d.get(), &d, nullptr, s.sc.put()));
    HR(g.d2dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, s.dc.put()));
    Com<IDXGISurface> surf;
    HR(s.sc->GetBuffer(0, __uuidof(IDXGISurface), (void**)surf.put()));
    D2D1_BITMAP_PROPERTIES1 bp = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                   PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    HR(s.dc->CreateBitmapFromDxgiSurface(surf.get(), &bp, s.target.put()));
    s.dc->SetTarget(s.target.get());
    HR(g.dcomp->CreateTargetForHwnd(hwnd, TRUE, s.ct.put()));
    HR(g.dcomp->CreateVisual(s.vis.put()));
    HR(s.vis->SetContent(s.sc.get()));
    HR(s.ct->SetRoot(s.vis.get()));
    HR(g.dcomp->Commit());
    return true;
}

static void SurfFree(Surf& s) {
    if (s.dc) s.dc->SetTarget(nullptr);
    s.target.reset();
    s.dc.reset();
    s.vis.reset();
    s.ct.reset();
    s.sc.reset();
}

// ---------------------------------------------------------------- lienzo

static Surf g_cs, g_rs;
static Com<ID2D1SolidColorBrush> g_bYellow, g_bBlack, g_bWhite, g_bPanel, g_bTickA, g_bTickB;
static Com<ID2D1StrokeStyle> g_round;
static Com<IDWriteTextFormat> g_tf;

static D2D1_RECT_F RF(const RECT& r) { return RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom); }

static void RenderCanvas() {
    g_dirty = false;
    if (!g_cs.dc) return;
    ID2D1DeviceContext* dc = g_cs.dc.get();
    dc->BeginDraw();
    dc->Clear(ColorF(0, 0, 0, 0));
    // etiqueta visible
    const wchar_t* label = L"LIENZO · esto SÍ debe verse en Discord";
    dc->FillRoundedRectangle(RoundedRect(RectF(40, 40, 620, 92), 8, 8), g_bPanel.get());
    dc->DrawText(label, (UINT32)wcslen(label), g_tf.get(), RectF(58, 48, 620, 92), g_bWhite.get());
    // trazo de prueba con borde de contraste
    D2D1_RECT_F b = RF(Lay::block);
    dc->FillRectangle(RectF(b.left - 4, b.top - 4, b.right + 4, b.bottom + 4), g_bBlack.get());
    dc->FillRectangle(b, g_bYellow.get());
    // trazos a mano
    for (int pass = 0; pass < 2; ++pass) {
        ID2D1SolidColorBrush* br = pass ? g_bYellow.get() : g_bBlack.get();
        float wdt = pass ? 8.f : 14.f;
        for (auto& s : g_strokes) {
            if (s.size() == 1) dc->DrawLine(s[0], s[0], br, wdt, g_round.get());
            for (size_t i = 1; i < s.size(); ++i) dc->DrawLine(s[i - 1], s[i], br, wdt, g_round.get());
        }
    }
    if (g_tick >= 0) dc->FillRectangle(RF(Lay::tick), (g_tick & 1) ? g_bTickA.get() : g_bTickB.get());
    HRESULT hr = dc->EndDraw();
    if (FAILED(hr)) Log("  EndDraw -> 0x%08lX", (unsigned long)hr);
    hr = g_cs.sc->Present(1, 0);
    if (FAILED(hr)) Log("  Present -> 0x%08lX", (unsigned long)hr);
    ++g_presents;
}

static void ZOrder() {
    for (HWND h : {g_canvas, g_radial, g_bar})
        if (h) SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void SetMouseMode(bool mouse) {
    LONG_PTR ex = GetWindowLongPtrW(g_canvas, GWL_EXSTYLE);
    const LONG_PTR TL = WS_EX_TRANSPARENT | WS_EX_LAYERED;
    if (g_variant == 'C') ex = mouse ? (ex | WS_EX_TRANSPARENT) : (ex & ~(LONG_PTR)WS_EX_TRANSPARENT);
    else ex = mouse ? (ex | TL) : (ex & ~TL);
    SetWindowLongPtrW(g_canvas, GWL_EXSTYLE, ex);
    if (g_variant == 'B' && mouse) SetLayeredWindowAttributes(g_canvas, 0, 255, LWA_ALPHA);
    g_mouseMode = mouse;
}

static bool CanvasCreate(char v) {
    g_variant = v;
    int w = g_mon.right - g_mon.left, h = g_mon.bottom - g_mon.top;
    DWORD ex = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    if (v == 'C') ex |= WS_EX_LAYERED;  // en C, LAYERED va siempre puesto
    h -= g_shrink;
    g_canvas = CreateWindowExW(ex, L"SpikeCanvas", L"", WS_POPUP, g_mon.left, g_mon.top, w, h, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    if (!g_canvas) { Log("  CreateWindowEx(lienzo) falló: %lu", GetLastError()); return false; }
    if (g_nonRude) SetPropW(g_canvas, L"NonRudeHWND", (HANDLE)TRUE);
    if (v == 'C' && !SetLayeredWindowAttributes(g_canvas, 0, 255, LWA_ALPHA))
        Log("  SetLayeredWindowAttributes falló: %lu", GetLastError());
    if (!SurfInit(g_cs, g_canvas, w, h)) return false;
    ID2D1DeviceContext* dc = g_cs.dc.get();
    HR(dc->CreateSolidColorBrush(ColorF(1.f, 221 / 255.f, 0.f), g_bYellow.put()));
    HR(dc->CreateSolidColorBrush(ColorF(0, 0, 0), g_bBlack.put()));
    HR(dc->CreateSolidColorBrush(ColorF(1, 1, 1), g_bWhite.put()));
    HR(dc->CreateSolidColorBrush(ColorF(0.08f, 0.08f, 0.1f, 0.85f), g_bPanel.put()));
    HR(dc->CreateSolidColorBrush(ColorF(1, 0.5f, 0), g_bTickA.put()));
    HR(dc->CreateSolidColorBrush(ColorF(0, 0.6f, 1), g_bTickB.put()));
    HR(g_gfx->d2f->CreateStrokeStyle(StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                           D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                     nullptr, 0, g_round.put()));
    if (!g_tf)
        HR(g_gfx->dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                       DWRITE_FONT_STRETCH_NORMAL, 28.f, L"es-es", g_tf.put()));
    RenderCanvas();
    ShowWindow(g_canvas, SW_SHOWNOACTIVATE);
    g_mouseMode = false;
    ZOrder();
    return true;
}

static void CanvasDestroy() {
    g_bYellow.reset(); g_bBlack.reset(); g_bWhite.reset(); g_bPanel.reset(); g_bTickA.reset(); g_bTickB.reset();
    g_round.reset();
    SurfFree(g_cs);
    if (g_gfx) g_gfx->dcomp->Commit();
    if (g_canvas) DestroyWindow(g_canvas);
    g_canvas = nullptr;
}

static LRESULT CALLBACK CanvasProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_LBUTTONDOWN:
        ++g_canvasClicks;
        if (g_record) {
            g_strokes.push_back({Point2F((float)(short)LOWORD(l), (float)(short)HIWORD(l))});
            g_drawing = true;
            g_dirty = true;
            SetCapture(h);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (g_drawing) {
            g_strokes.back().push_back(Point2F((float)(short)LOWORD(l), (float)(short)HIWORD(l)));
            g_dirty = true;
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_drawing) { g_drawing = false; ReleaseCapture(); }
        return 0;
    case WM_RBUTTONDOWN:
        if (!g_auto) { g_strokes.clear(); g_dirty = true; }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- barra y radial falsos (privados)

static bool g_zoomOn = false;
static LRESULT CALLBACK BarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HBRUSH bg = CreateSolidBrush(RGB(255, 0, 255));
        FillRect(dc, &r, bg);
        DeleteObject(bg);
        HFONT f = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ old = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
        wchar_t t[256];
        swprintf(t, 256, L"BARRA: no debe verse en Discord\nCtrl+Alt+ D:%ls  Z:%ls  V:%ls  Q salir",
                 g_mouseMode ? L"ratón" : L"DIBUJO", g_zoomOn ? L"zoom" : L"sin zoom", g_private ? L"oculta" : L"VISIBLE");
        RECT tr = {8, 6, r.right - 6, r.bottom - 4};
        DrawTextW(dc, t, -1, &tr, DT_LEFT);
        SelectObject(dc, old);
        DeleteObject(f);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK RadialProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(h, m, w, l);
}

static void RenderRadial() {
    ID2D1DeviceContext* dc = g_rs.dc.get();
    dc->BeginDraw();
    dc->Clear(ColorF(0, 0, 0, 0));
    Com<ID2D1SolidColorBrush> g;
    dc->CreateSolidColorBrush(ColorF(0, 1, 0), g.put());
    float c = Lay::radialSize / 2.f;
    dc->DrawEllipse(Ellipse(Point2F(c, c), 80, 80), g.get(), 20);
    dc->EndDraw();
    g_rs.sc->Present(1, 0);
}

static bool Exclude(HWND h, bool on) {
    BOOL ok = SetWindowDisplayAffinity(h, on ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    DWORD e = ok ? 0 : GetLastError();
    DWORD cur = 0;
    GetWindowDisplayAffinity(h, &cur);
    Log("  SetWindowDisplayAffinity(%s, %s) = %d (err %lu); ahora 0x%lX", Name(h), on ? "EXCLUDEFROMCAPTURE" : "NONE", ok, e, cur);
    return ok;
}

static bool CreatePrivateWindows() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    g_bar = CreateWindowExW(ex, L"SpikeBar", L"", WS_POPUP, g_mon.left + Lay::bar.left, g_mon.top + Lay::bar.top,
                            Lay::bar.right - Lay::bar.left, Lay::bar.bottom - Lay::bar.top, nullptr, nullptr, inst, nullptr);
    g_radial = CreateWindowExW(ex | WS_EX_NOREDIRECTIONBITMAP, L"SpikeRadial", L"", WS_POPUP,
                               g_mon.left + Lay::radial.x, g_mon.top + Lay::radial.y, Lay::radialSize, Lay::radialSize,
                               nullptr, nullptr, inst, nullptr);
    if (!g_bar || !g_radial) { Log("  No se pudieron crear barra/radial: %lu", GetLastError()); return false; }
    if (!SurfInit(g_rs, g_radial, Lay::radialSize, Lay::radialSize)) return false;
    RenderRadial();
    Exclude(g_bar, true);
    Exclude(g_radial, true);
    ShowWindow(g_bar, SW_SHOWNOACTIVATE);
    ShowWindow(g_radial, SW_SHOWNOACTIVATE);
    ZOrder();
    return true;
}

// ---------------------------------------------------------------- bucle de mensajes

static void OnHotkey(int id);
static void HandleMsg(MSG& m) {
    if (m.message == WM_QUIT) { g_abort = true; return; }
    if (m.message == WM_HOTKEY && !m.hwnd) { OnHotkey((int)m.wParam); return; }
    TranslateMessage(&m);
    DispatchMessageW(&m);
}

static void PumpNow() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) HandleMsg(m);
    if (g_dirty) RenderCanvas();
}

static void PumpFor(DWORD ms) {
    ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        PumpNow();
        ULONGLONG now = GetTickCount64();
        if (now >= end || g_abort) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, (DWORD)(end - now), QS_ALLINPUT);
    }
}

// ---------------------------------------------------------------- captura (Desktop Duplication)

struct Cap {
    Com<ID3D11Device> dev;
    Com<ID3D11DeviceContext> ctx;
    Com<IDXGIOutputDuplication> dup;
    Com<ID3D11Texture2D> stg;
    Com<IDXGIAdapter1> adapter;
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    bool have = false;
};
static Cap* g_cap;

static bool CapInit(Cap& c, bool verbose) {
    Com<IDXGIFactory1> f;
    HR(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)f.put()));
    for (UINT i = 0;; ++i) {
        Com<IDXGIAdapter1> a;
        if (f->EnumAdapters1(i, a.put()) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT j = 0;; ++j) {
            Com<IDXGIOutput> o;
            if (a->EnumOutputs(j, o.put()) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC od;
            o->GetDesc(&od);
            if (od.Monitor != g_hmon) continue;
            DXGI_ADAPTER_DESC1 ad;
            a->GetDesc1(&ad);
            if (verbose) Log("  Captura con: %ls (la gráfica conectada al monitor), rotación %d", ad.Description, (int)od.Rotation);
            HR(D3D11CreateDevice(a.get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, c.dev.put(),
                                 nullptr, c.ctx.put()));
            Com<IDXGIOutput1> o1;
            HR(o.as(o1));
            HR(o1->DuplicateOutput(c.dev.get(), c.dup.put()));
            DXGI_OUTDUPL_DESC dd;
            c.dup->GetDesc(&dd);
            c.w = dd.ModeDesc.Width;
            c.h = dd.ModeDesc.Height;
            D3D11_TEXTURE2D_DESC td{};
            td.Width = c.w;
            td.Height = c.h;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = dd.ModeDesc.Format;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_STAGING;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            HR(c.dev->CreateTexture2D(&td, nullptr, c.stg.put()));
            c.px.assign((size_t)c.w * c.h, 0);
            c.adapter.reset();
            a.as(c.adapter);
            if (verbose) Log("  Duplicación: %dx%d, formato %d", c.w, c.h, (int)dd.ModeDesc.Format);
            return true;
        }
    }
    Log("  No se encontró la salida DXGI del monitor");
    return false;
}

// Lee fotogramas durante ms; llama a onFrame con cada imagen nueva del escritorio.
template <class F> static int CapPump(Cap& c, DWORD ms, F onFrame) {
    ULONGLONG end = GetTickCount64() + ms;
    int n = 0;
    while (!g_abort) {
        if (g_tick >= 0) { ++g_tick; g_dirty = true; }
        PumpNow();
        ULONGLONG now = GetTickCount64();
        if (now >= end) break;
        DXGI_OUTDUPL_FRAME_INFO fi;
        Com<IDXGIResource> res;
        HRESULT hr = c.dup->AcquireNextFrame((UINT)std::min<ULONGLONG>(end - now, 15), &fi, res.put());
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) continue;
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            Log("  captura: acceso perdido, se reinicia");
            c.dup.reset(); c.stg.reset(); c.ctx.reset(); c.dev.reset();
            if (!CapInit(c, false)) return n;
            continue;
        }
        if (FAILED(hr)) { Log("  AcquireNextFrame -> 0x%08lX", (unsigned long)hr); break; }
        if (fi.LastPresentTime.QuadPart != 0 || !c.have) {
            Com<ID3D11Texture2D> tex;
            if (SUCCEEDED(res.as(tex))) {
                c.ctx->CopyResource(c.stg.get(), tex.get());
                D3D11_MAPPED_SUBRESOURCE mp;
                if (SUCCEEDED(c.ctx->Map(c.stg.get(), 0, D3D11_MAP_READ, 0, &mp))) {
                    for (int y = 0; y < c.h; ++y)
                        memcpy(&c.px[(size_t)y * c.w], (BYTE*)mp.pData + (size_t)y * mp.RowPitch, (size_t)c.w * 4);
                    c.ctx->Unmap(c.stg.get(), 0);
                    c.have = true;
                    ++n;
                    onFrame();
                }
            }
        }
        c.dup->ReleaseFrame();
    }
    return n;
}

static void Snapshot() { CapPump(*g_cap, 350, [] {}); }

static uint32_t Px(int x, int y) { return g_cap->px[(size_t)y * g_cap->w + x]; }
static bool Near(uint32_t p, int r, int g, int b, int tol = 40) {
    int pr = (p >> 16) & 255, pg = (p >> 8) & 255, pb = p & 255;
    return abs(pr - r) <= tol && abs(pg - g) <= tol && abs(pb - b) <= tol;
}
static double Frac(RECT rc, int r, int g, int b) {
    long n = 0, k = 0;
    for (int y = rc.top; y < rc.bottom; ++y)
        for (int x = rc.left; x < rc.right; ++x) {
            ++n;
            if (Near(Px(x, y), r, g, b)) ++k;
        }
    return n ? 100.0 * k / n : 0;
}
static RECT Inset(RECT r, int d) { return {r.left + d, r.top + d, r.right - d, r.bottom - d}; }
static bool IsYellow(uint32_t p) { return Near(p, 255, 221, 0); }
static bool IsDiana(uint32_t p) { return Near(p, 20, 40, 120); }
static bool BlockVisible() { return Frac(Inset(Lay::block, 3), 255, 221, 0) > 90; }
static bool BlockVisibleFast() {
    const RECT& b = Lay::block;
    int cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2;
    POINT pts[] = {{cx, cy}, {b.left + 10, b.top + 10}, {b.right - 10, b.top + 10}, {b.left + 10, b.bottom - 10}, {b.right - 10, b.bottom - 10}};
    for (POINT p : pts)
        if (!IsYellow(Px(p.x, p.y))) return false;
    return true;
}
static bool SeeDiana() { return IsDiana(Px(Lay::seePt.x, Lay::seePt.y)); }

// % de píxeles del aro (r 74..86) de un color, y % del hueco central (r < 50)
static void RadialFracs(double& ringGreen, double& holeDiana) {
    int cx = Lay::radial.x + Lay::radialSize / 2, cy = Lay::radial.y + Lay::radialSize / 2;
    long rn = 0, rk = 0, hn = 0, hk = 0;
    for (int y = cy - 100; y < cy + 100; ++y)
        for (int x = cx - 100; x < cx + 100; ++x) {
            double d = std::hypot(x - cx + 0.5, y - cy + 0.5);
            if (d >= 74 && d <= 86) { ++rn; if (Near(Px(x, y), 0, 255, 0)) ++rk; }
            if (d < 50) { ++hn; if (IsDiana(Px(x, y))) ++hk; }
        }
    ringGreen = rn ? 100.0 * rk / rn : 0;
    holeDiana = hn ? 100.0 * hk / hn : 0;
}

static void SaveCrop(const wchar_t* name) {
    if (g_outDir.empty() || !g_cap || !g_cap->have) return;
    RECT r = {0, 0, std::min(1250, g_cap->w), std::min(700, g_cap->h)};
    int w = r.right - r.left, h = r.bottom - r.top;
    std::wstring path = g_outDir + L"\\" + name + L".bmp";
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return;
    BITMAPFILEHEADER bf{};
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof bi;
    bi.biWidth = w;
    bi.biHeight = -h;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    bf.bfType = 0x4D42;
    bf.bfOffBits = sizeof bf + sizeof bi;
    bf.bfSize = bf.bfOffBits + (DWORD)(w * h * 4);
    fwrite(&bf, sizeof bf, 1, f);
    fwrite(&bi, sizeof bi, 1, f);
    for (int y = 0; y < h; ++y) fwrite(&g_cap->px[(size_t)(r.top + y) * g_cap->w + r.left], 4, w, f);
    fclose(f);
}

// ---------------------------------------------------------------- Diana y clics seguros

static bool LaunchDiana(bool topmost) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash + 1, L"Diana.exe");
    wchar_t cmd[MAX_PATH + 32];
    swprintf(cmd, MAX_PATH + 32, L"\"%ls\" %lu", path, GetCurrentProcessId());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(path, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Log("  No se pudo lanzar Diana.exe: %lu", GetLastError());
        return false;
    }
    WaitForInputIdle(pi.hProcess, 5000);
    CloseHandle(pi.hThread);
    g_dianaProc = pi.hProcess;
    for (int i = 0; i < 60 && !g_diana; ++i) {
        for (HWND w = FindWindowExW(nullptr, nullptr, L"PizarraDiana", nullptr); w; w = FindWindowExW(nullptr, w, L"PizarraDiana", nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == pi.dwProcessId) g_diana = w;
        }
        if (!g_diana) Sleep(50);
    }
    if (!g_diana) { Log("  No aparece la ventana de Diana"); return false; }
    SetWindowPos(g_diana, topmost ? HWND_TOPMOST : HWND_TOP, g_mon.left + Lay::diana.left, g_mon.top + Lay::diana.top,
                 Lay::diana.right - Lay::diana.left, Lay::diana.bottom - Lay::diana.top, SWP_SHOWWINDOW);
    return true;
}

static long DianaClicks() {
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(g_diana, WM_APP + 1, 0, 0, SMTO_ABORTIFHUNG, 500, &r)) return -1;
    return (long)r;
}

// Ventana visible más alta en p, sin contar el lienzo ni ventanas que dejan pasar clics.
static HWND TopForeignAt(POINT p) {
    for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == g_canvas || !IsWindowVisible(w)) continue;
        BOOL cloaked = FALSE;
        DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (cloaked) continue;
        LONG ex = GetWindowLongW(w, GWL_EXSTYLE);
        if ((ex & WS_EX_TRANSPARENT) && (ex & WS_EX_LAYERED)) continue;
        RECT r;
        if (GetWindowRect(w, &r) && PtInRect(&r, p)) return w;
    }
    return nullptr;
}

static POINT Abs(POINT rel) { return {g_mon.left + rel.x, g_mon.top + rel.y}; }

// Coloca el cursor y comprueba que debajo está Diana. Si no, aborta todo.
static bool SafeAim(POINT rel) {
    if (g_abort) return false;
    POINT p = Abs(rel), c{};
    for (int i = 0;; ++i) {
        if (!SetCursorPos(p.x, p.y)) { Log("  ABORTADO: SetCursorPos falló"); g_abort = true; return false; }
        PumpFor(60);
        GetCursorPos(&c);
        if (c.x == p.x && c.y == p.y) break;
        if (i == 0) Log("  el ratón se está moviendo; espero a que se quede quieto");
        if (i >= 20 || g_abort) {
            Log("  ABORTADO: cursor en (%ld,%ld), se esperaba (%ld,%ld): el ratón no se queda quieto", c.x, c.y, p.x, p.y);
            g_abort = true;
            return false;
        }
        PumpFor(250);
    }
    HWND top = TopForeignAt(p);
    if (top != g_diana) {
        wchar_t cls[64] = L"";
        if (top) GetClassNameW(top, cls, 64);
        Log("  ABORTADO: bajo el cursor no está Diana.exe sino %s (clase %ls); no se hace clic", Name(top), cls);
        g_abort = true;
        return false;
    }
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) { Log("  ABORTADO: el botón izquierdo ya está pulsado"); g_abort = true; return false; }
    return true;
}

static bool SendButton(bool down) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    if (down) g_buttonDown = true;
    bool ok = SendInput(1, &in, sizeof in) == 1;
    if (!down) g_buttonDown = false;
    return ok;
}

static bool SafeClick(POINT rel) {
    if (!SafeAim(rel)) return false;
    if (!SendButton(true) || !SendButton(false)) { Log("  SendInput falló: %lu", GetLastError()); g_abort = true; return false; }
    PumpFor(150);
    ZOrder();  // Diana es topmost: al activarse sube por encima del lienzo
    PumpFor(50);
    return true;
}

// ---------------------------------------------------------------- estado del shell (pantalla completa)

static void LogShellState(const char* when) {
    QUERY_USER_NOTIFICATION_STATE q{};
    SHQueryUserNotificationState(&q);
    const char* names[] = {"?", "NOT_PRESENT", "BUSY", "RUNNING_D3D_FULL_SCREEN", "PRESENTATION_MODE", "ACCEPTS_NOTIFICATIONS", "QUIET_TIME", "APP"};
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    LONG ex = tray ? GetWindowLongW(tray, GWL_EXSTYLE) : 0;
    Log("  %s: notificaciones=%s, barra de tareas topmost=%s, primer plano=%s", when, (q >= 1 && q <= 7) ? names[q] : "?",
        YN(ex & WS_EX_TOPMOST), Name(GetForegroundWindow()));
}

// ---------------------------------------------------------------- medidas

struct Meas { ULONGLONG cpu; SIZE_T priv, ws; long presents; ULONGLONG t; };
static Meas Take() {
    Meas m{};
    FILETIME c, e, k, u;
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    m.cpu = ((ULONGLONG)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((ULONGLONG)u.dwHighDateTime << 32 | u.dwLowDateTime);
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pmc, sizeof pmc);
    m.priv = pmc.PrivateUsage;
    m.ws = pmc.WorkingSetSize;
    m.presents = g_presents;
    m.t = GetTickCount64();
    return m;
}

struct GpuQ { PDH_HQUERY q = nullptr; PDH_HCOUNTER c = nullptr; };
static bool GpuStart(GpuQ& g) {
    if (PdhOpenQueryW(nullptr, 0, &g.q) != ERROR_SUCCESS) return false;
    if (PdhAddEnglishCounterW(g.q, L"\\GPU Engine(*)\\Utilization Percentage", 0, &g.c) != ERROR_SUCCESS) return false;
    PdhCollectQueryData(g.q);
    return true;
}
static double GpuEnd(GpuQ& g, double* maxEng) {
    *maxEng = -1;
    if (!g.q) return -1;
    PdhCollectQueryData(g.q);
    DWORD size = 0, count = 0;
    PdhGetFormattedCounterArrayW(g.c, PDH_FMT_DOUBLE, &size, &count, nullptr);
    std::vector<BYTE> buf(size + 16);
    auto* it = (PDH_FMT_COUNTERVALUE_ITEM_W*)buf.data();
    double sum = -1;
    if (PdhGetFormattedCounterArrayW(g.c, PDH_FMT_DOUBLE, &size, &count, it) == ERROR_SUCCESS) {
        wchar_t tag[32];
        swprintf(tag, 32, L"pid_%lu_", GetCurrentProcessId());
        sum = 0;
        *maxEng = 0;
        for (DWORD i = 0; i < count; ++i)
            if (wcsstr(it[i].szName, tag) && it[i].FmtValue.CStatus == ERROR_SUCCESS) {
                sum += it[i].FmtValue.doubleValue;
                *maxEng = std::max(*maxEng, it[i].FmtValue.doubleValue);
            }
    }
    PdhCloseQuery(g.q);
    g.q = nullptr;
    return sum;
}

static void LogMeas(const char* what, const Meas& a, const Meas& b, double gpuSum, double gpuMax) {
    double secs = (b.t - a.t) / 1000.0;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    double cpuMs = (b.cpu - a.cpu) / 10000.0;
    Log("  %s (%.1f s): fotogramas %ld (%.1f/s), CPU %.0f ms (%.2f %% de un núcleo, %.3f %% del total con %lu núcleos)", what,
        secs, b.presents - a.presents, (b.presents - a.presents) / secs, cpuMs, cpuMs / (secs * 10.0),
        cpuMs / (secs * 10.0 * si.dwNumberOfProcessors), si.dwNumberOfProcessors);
    Log("     memoria privada %.1f MB, conjunto de trabajo %.1f MB, GPU (motores de este proceso) suma %.2f %%, máx. %.2f %%",
        b.priv / 1048576.0, b.ws / 1048576.0, gpuSum, gpuMax);
}

// ---------------------------------------------------------------- pruebas

struct VarRes { char v; bool visDraw, visMouse, seeDiana, passMouse, caughtDraw, passBack; int frames, missing; };

static void Flicker(VarRes& r) {
    bool mouse = g_mouseMode;
    g_tick = 0;
    for (int i = 0; i < 20 && !g_abort; ++i) {
        mouse = !mouse;
        SetMouseMode(mouse);
        CapPump(*g_cap, 60, [&] {
            ++r.frames;
            if (BlockVisibleFast()) return;
            if (++r.missing == 1) {
                const RECT& b = Lay::block;
                Log("  primer fotograma sin trazo: centro 0x%08X, esquina 0x%08X (modo %s, tick %d)",
                    Px((b.left + b.right) / 2, (b.top + b.bottom) / 2), Px(b.left + 10, b.top + 10),
                    g_mouseMode ? "ratón" : "dibujo", g_tick);
                wchar_t nm[32];
                swprintf(nm, 32, L"parpadeo_%c", r.v);
                SaveCrop(nm);
            }
        });
    }
    if (!g_mouseMode) SetMouseMode(true);
    g_tick = -1;
    g_dirty = true;
    PumpFor(50);
    Log("  parpadeo: 20 alternancias, %d fotogramas capturados, %d sin el trazo", r.frames, r.missing);
}

static bool TestVariant(char v, VarRes& r) {
    r = {};
    r.v = v;
    Log("");
    Log("[2.%c] %s", v,
        v == 'A' ? "alternar WS_EX_TRANSPARENT|WS_EX_LAYERED, sin SetLayeredWindowAttributes"
        : v == 'B' ? "alternar WS_EX_TRANSPARENT|WS_EX_LAYERED + SetLayeredWindowAttributes(255, LWA_ALPHA)"
                   : "WS_EX_LAYERED siempre (+SLWA 255), alternar solo WS_EX_TRANSPARENT");
    if (!CanvasCreate(v)) return false;
    Snapshot();
    r.visDraw = BlockVisible();
    Log("  modo dibujo: trazo visible en la captura = %s", YN(r.visDraw));

    SetMouseMode(true);
    Snapshot();
    r.visMouse = BlockVisible();
    r.seeDiana = SeeDiana();
    Log("  modo ratón: trazo visible = %s; Diana se ve a través del lienzo = %s", YN(r.visMouse), YN(r.seeDiana));
    wchar_t nm[32];
    swprintf(nm, 32, L"variante_%c_raton", v);
    SaveCrop(nm);

    long d0 = DianaClicks(), c0 = g_canvasClicks;
    if (!SafeClick(Lay::clickPt)) return false;
    long d1 = DianaClicks(), c1 = g_canvasClicks;
    r.passMouse = d1 == d0 + 1 && c1 == c0;
    Log("  modo ratón: clic → Diana +%ld, lienzo +%ld → %s", d1 - d0, c1 - c0, r.passMouse ? "PASA al otro proceso" : "FALLO");

    HWND prev = GetForegroundWindow();
    SetMouseMode(false);
    if (!SafeClick(Lay::clickPt)) return false;
    long d2 = DianaClicks(), c2 = g_canvasClicks;
    r.caughtDraw = d2 == d1 && c2 == c1 + 1;
    Log("  modo dibujo: clic → Diana +%ld, lienzo +%ld → %s", d2 - d1, c2 - c1, r.caughtDraw ? "lo recibe el lienzo" : "FALLO");
    HWND fgDraw = GetForegroundWindow();
    LogShellState("modo dibujo tras el clic");

    SetMouseMode(true);
    if (GetForegroundWindow() == g_canvas && prev && prev != g_canvas) SetForegroundWindow(prev);
    PumpFor(80);
    Log("  foco: antes=%s, tras clic en el lienzo=%s, al volver a ratón=%s", Name(prev), Name(fgDraw), Name(GetForegroundWindow()));
    LogShellState("modo ratón");

    if (!SafeClick(Lay::clickPt)) return false;
    long d3 = DianaClicks(), c3 = g_canvasClicks;
    r.passBack = d3 == d2 + 1 && c3 == c2;
    Log("  vuelta a modo ratón: clic → Diana +%ld, lienzo +%ld → %s", d3 - d2, c3 - c2, r.passBack ? "PASA" : "FALLO");

    Flicker(r);
    CanvasDestroy();
    PumpFor(50);
    return !g_abort;
}

static bool TestCapture() {
    Log("");
    Log("[3] Captura con Desktop Duplication: trazo sí, barra y radial no");
    Snapshot();
    SaveCrop(L"captura_excluidas");
    bool stroke = BlockVisible();
    RECT barIn = Inset(Lay::bar, 2);
    double bar1 = Frac(barIn, 255, 0, 255), under1 = Frac(barIn, 20, 40, 120), ring1, hole1;
    RadialFracs(ring1, hole1);
    Log("  excluidas: trazo visible %s; barra %.1f %% magenta (%.1f %% Diana debajo); aro del radial %.1f %% verde (centro %.1f %% Diana)",
        YN(stroke), bar1, under1, ring1, hole1);

    Log("  CONTROL: se quita la exclusión");
    Exclude(g_bar, false);
    Exclude(g_radial, false);
    Snapshot();
    SaveCrop(L"captura_control");
    double bar2 = Frac(barIn, 255, 0, 255), ring2, hole2;
    RadialFracs(ring2, hole2);
    Log("  sin exclusión: barra %.1f %% magenta; aro %.1f %% verde; centro del radial %.1f %% Diana (ventana pequeña transparente)",
        bar2, ring2, hole2);

    Exclude(g_bar, true);
    Exclude(g_radial, true);
    Snapshot();
    double bar3 = Frac(barIn, 255, 0, 255), ring3, hole3;
    RadialFracs(ring3, hole3);
    Log("  excluidas otra vez: barra %.1f %% magenta; aro %.1f %% verde", bar3, ring3);
    bool ok = stroke && bar1 < 5 && ring1 < 5 && bar2 > 60 && ring2 > 80 && bar3 < 5 && ring3 < 5;
    Log("  RESULTADO [3]: %s", ok ? "OK (el control demuestra que la exclusión es la causa)" : "FALLO o no concluyente");
    return ok;
}

static void TestMag() {
    Log("");
    Log("[4] Zoom en vivo con MagSetFullscreenTransform");
    if (!MagLoad()) { Log("  RESULTADO [4]: no disponible → descartar zoom en vivo"); return; }
    Snapshot();
    std::vector<uint32_t> before = g_cap->px;
    long y0 = 0;
    for (uint32_t p : before) y0 += IsYellow(p);
    int ox = g_mon.left + 150, oy = g_mon.top + 100;
    bool set = MagZoom(2.0f, ox, oy);
    CapPump(*g_cap, 900, [] {});
    SaveCrop(L"zoom_durante");
    long y1 = 0, changed = 0;
    for (size_t i = 0; i < g_cap->px.size(); ++i) {
        y1 += IsYellow(g_cap->px[i]);
        changed += (g_cap->px[i] & 0xFFFFFF) != (before[i] & 0xFFFFFF);
    }
    MagRestore();
    Snapshot();
    long y2 = 0;
    for (uint32_t p : g_cap->px) y2 += IsYellow(p);
    double ratio = y0 ? (double)y1 / y0 : 0;
    Log("  píxeles amarillos: antes %ld, con zoom %ld (×%.2f), después %ld; píxeles cambiados con zoom %.1f %%", y0, y1, ratio,
        y2, 100.0 * changed / g_cap->px.size());
    bool visible = set && ratio > 2.5;
    Log("  RESULTADO [4]: %s", !set ? "la llamada falla → descartar zoom en vivo"
                           : visible ? "el zoom SÍ aparece en Desktop Duplication (falta confirmarlo en Discord)"
                                     : "el zoom NO aparece en la captura → descartar zoom en vivo");
}

// [7] ¿Trata Windows el lienzo como pantalla completa (notificaciones BUSY, barra de tareas por debajo)?
static void TestRude(char v) {
    Log("");
    Log("[7] Evitar que Windows trate el lienzo como pantalla completa");
    CanvasDestroy();
    PumpFor(700);
    LogShellState("sin lienzo");
    struct { const char* name; int shrink; bool nonRude; } tries[] = {
        {"lienzo del tamaño del monitor", 0, false},
        {"propiedad NonRudeHWND", 0, true},
        {"lienzo 1 px más bajo", 1, false},
    };
    for (auto& t : tries) {
        if (g_abort) break;
        g_shrink = t.shrink;
        g_nonRude = t.nonRude;
        Log("  -- %s", t.name);
        if (!CanvasCreate(v)) break;
        SetMouseMode(true);
        PumpFor(700);
        LogShellState("ratón");
        HWND prev = GetForegroundWindow();
        SetMouseMode(false);
        if (!SafeClick(Lay::clickPt)) break;  // activa el lienzo
        PumpFor(700);
        LogShellState("dibujo, lienzo activo");
        SetMouseMode(true);
        if (GetForegroundWindow() == g_canvas && prev) SetForegroundWindow(prev);
        PumpFor(700);
        LogShellState("ratón otra vez");
        CanvasDestroy();
        PumpFor(600);
        LogShellState("lienzo destruido");
    }
    g_shrink = 0;
    g_nonRude = false;
    if (!g_abort) { CanvasCreate(v); SetMouseMode(true); PumpFor(200); }
}

static void TestConsumption() {
    Log("");
    Log("[5] Consumo (lienzo con trazo, sin captura activa)");
    SetMouseMode(true);
    PumpFor(500);
    LogVram(g_gfx->adapter.get(), "Lienzo");
    // CPU y fotogramas sin contadores PDH (son caros); luego la GPU aparte
    Meas a = Take();
    PumpFor(5000);
    Meas b = Take();
    LogMeas("reposo, modo ratón", a, b, -1, -1);
    GpuQ gq;
    bool gpuOk = GpuStart(gq);
    a = Take();
    PumpFor(4000);
    b = Take();
    double gm = -1, gs = gpuOk ? GpuEnd(gq, &gm) : -1;
    Log("     GPU en reposo (4 s, motores de este proceso): suma %.2f %%, máx. %.2f %%; fotogramas %ld", gs, gm, b.presents - a.presents);
    if (g_abort) return;

    // dibujar: 3 vueltas de espiral en 3 s, moviendo el cursor cada ~4 ms
    SetMouseMode(false);
    g_record = true;
    POINT c = Abs(Lay::circleC);
    if (!SafeAim({Lay::circleC.x + 70, Lay::circleC.y})) return;
    GpuQ gq2;
    gpuOk = GpuStart(gq2);
    a = Take();
    SendButton(true);
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        double t = (GetTickCount64() - t0) / 3000.0;
        if (t >= 1 || g_abort) break;
        double ang = t * 6 * 3.14159265, rad = 70 - 30 * t;
        SetCursorPos(c.x + (int)(rad * cos(ang)), c.y + (int)(rad * sin(ang)));
        PumpFor(4);
    }
    SendButton(false);
    PumpFor(100);
    b = Take();
    gs = gpuOk ? GpuEnd(gq2, &gm) : -1;
    size_t pts = g_strokes.empty() ? 0 : g_strokes.back().size();
    LogMeas("dibujando", a, b, gs, gm);
    Log("     puntos recibidos en el trazo: %zu", pts);
    g_record = false;
    SetMouseMode(true);
    PumpFor(300);
    g_strokes.clear();
    g_dirty = true;
    PumpFor(100);
}

static void TestAdapters(const wchar_t* logPath) {
    Log("");
    Log("[6] Memoria según la gráfica del lienzo (un proceso nuevo por gráfica)");
    Com<IDXGIFactory1> f;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)f.put()))) return;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    for (UINT i = 0; !g_abort; ++i) {
        Com<IDXGIAdapter1> a;
        if (f->EnumAdapters1(i, a.put()) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 d;
        a->GetDesc1(&d);
        if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        wchar_t cmd[2 * MAX_PATH + 64];
        swprintf(cmd, 2 * MAX_PATH + 64, L"\"%ls\" --mem %u --informe \"%ls\"", exe, i, logPath);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi;
        if (!CreateProcessW(exe, cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) continue;
        CloseHandle(pi.hThread);
        while (WaitForSingleObject(pi.hProcess, 50) == WAIT_TIMEOUT && !g_abort) PumpNow();
        CloseHandle(pi.hProcess);
    }
}

// Proceso hijo: lienzo en la gráfica idx, 1,5 s en reposo, medir y salir.
static int RunMem(UINT idx) {
    Meas base = Take();
    Com<IDXGIFactory1> f;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)f.put()))) return 1;
    Com<IDXGIAdapter1> a;
    if (FAILED(f->EnumAdapters1(idx, a.put()))) return 1;
    static Gfx g;
    g_gfx = &g;
    if (!GfxInit(g, a.get())) return 1;
    if (!CanvasCreate('C')) return 1;
    SetMouseMode(true);
    PumpFor(1500);
    Meas m = Take();
    Log("    memoria privada %.1f MB (antes de crear D3D %.1f MB), conjunto de trabajo %.1f MB", m.priv / 1048576.0,
        base.priv / 1048576.0, m.ws / 1048576.0);
    LogVram(g.adapter.get(), "    lienzo");
    CanvasDestroy();
    return 0;
}

// ---------------------------------------------------------------- modos

static bool RegisterClasses() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpfnWndProc = CanvasProc;
    wc.lpszClassName = L"SpikeCanvas";
    RegisterClassW(&wc);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpfnWndProc = BarProc;
    wc.lpszClassName = L"SpikeBar";
    RegisterClassW(&wc);
    wc.lpfnWndProc = RadialProc;
    wc.lpszClassName = L"SpikeRadial";
    RegisterClassW(&wc);
    return true;
}

static bool PickMonitor() {
    POINT p;
    GetCursorPos(&p);
    g_hmon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(g_hmon, &mi);
    g_mon = mi.rcMonitor;
    return g_mon.right - g_mon.left >= 1200 && g_mon.bottom - g_mon.top >= 700;
}

static bool MinPowerAdapter(Com<IDXGIAdapter1>& out) {
    Com<IDXGIFactory6> f6;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory6), (void**)f6.put()))) return false;
    return SUCCEEDED(f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_MINIMUM_POWER, __uuidof(IDXGIAdapter1), (void**)out.put()));
}

static void LogHeader(const char* mode) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    using RtlGetVersion_t = LONG(WINAPI*)(OSVERSIONINFOW*);
    auto rgv = (RtlGetVersion_t)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (rgv) rgv(&v);
    Log("Pizarra · fase 0 · %s · %04d-%02d-%02d %02d:%02d", mode, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    Log("Windows %lu.%lu.%lu; monitor (%ld,%ld)-(%ld,%ld) px físicos, DPI %u", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber,
        g_mon.left, g_mon.top, g_mon.right, g_mon.bottom, GetDpiForSystem());
}

static void Cleanup() {
    ReleaseButton();
    MagRestore();
    if (g_magInited && g_magUninit) g_magUninit();
    CanvasDestroy();
    SurfFree(g_rs);
    if (g_bar) DestroyWindow(g_bar);
    if (g_radial) DestroyWindow(g_radial);
    g_bar = g_radial = nullptr;
    if (g_dianaProc) { TerminateProcess(g_dianaProc, 0); CloseHandle(g_dianaProc); g_dianaProc = nullptr; }
}

// Diagnóstico: pintar varias veces seguidas sin tocar estilos y capturar tras cada vez.
static int RunDiag() {
    PickMonitor();
    LogHeader("diagnóstico de pintado");
    static Gfx g;
    static Cap cap;
    g_gfx = &g;
    g_cap = &cap;
    Com<IDXGIAdapter1> ad;
    MinPowerAdapter(ad);
    if (!GfxInit(g, ad.get()) || !CapInit(cap, true) || !LaunchDiana(true) || !CanvasCreate('B')) { Cleanup(); return 1; }
    SetMouseMode(true);
    for (int i = 0; i < 6 && !g_abort; ++i) {
        g_tick = i;
        RenderCanvas();
        Snapshot();
        const RECT& t = Lay::tick;
        Log("  present %ld: bloque %s, cuadrito 0x%08X", g_presents, YN(BlockVisible()), Px((t.left + t.right) / 2, (t.top + t.bottom) / 2));
        wchar_t nm[32];
        swprintf(nm, 32, L"diag_%d", i);
        SaveCrop(nm);
    }
    Cleanup();
    return 0;
}

static int RunAuto(const wchar_t* logPath) {
    POINT cursor0;
    GetCursorPos(&cursor0);
    if (!PickMonitor()) { Log("El monitor es demasiado pequeño para la disposición de prueba (mín. 1200x700)"); return 1; }
    LogHeader("pruebas automáticas");
    Log("");
    Log("[0] Preparación");
    LogShellState("antes de crear nada");
    static Gfx g;
    static Cap cap;
    g_gfx = &g;
    g_cap = &cap;
    Com<IDXGIAdapter1> ad;
    if (!MinPowerAdapter(ad)) Log("  No hay IDXGIFactory6; se usa la gráfica por defecto");
    if (!GfxInit(g, ad.get())) return 1;
    if (!CapInit(cap, true)) return 1;
    if (!LaunchDiana(true)) return 1;
    Log("  SetForegroundWindow(Diana) = %d", SetForegroundWindow(g_diana));
    if (!CreatePrivateWindows()) return 1;
    PumpFor(300);

    // [1] y [2]
    VarRes res[3];
    char chosen = 0;
    const char vars[] = {'A', 'B', 'C'};
    for (int i = 0; i < 3 && !g_abort; ++i) {
        if (!TestVariant(vars[i], res[i])) break;
        if (i == 0) Log("  RESULTADO [1]: trazo visible y resto transparente sobre otro programa: %s",
                        YN(res[0].visDraw && res[0].seeDiana));
        const VarRes& r = res[i];
        bool ok = r.visDraw && r.visMouse && r.passMouse && r.caughtDraw && r.passBack && r.missing == 0 && r.frames > 0;
        Log("  RESULTADO [2.%c]: %s", vars[i], ok ? "OK" : "FALLO");
        if (ok && !chosen) chosen = vars[i];
    }
    if (g_abort) { Cleanup(); return 2; }
    Log("");
    Log("Variante elegida para el resto: %c", chosen ? chosen : 'B');
    if (!CanvasCreate(chosen ? chosen : 'B')) { Cleanup(); return 1; }
    SetMouseMode(true);
    PumpFor(200);

    if (!g_abort) TestCapture();
    if (!g_abort) TestMag();
    if (!g_abort) TestRude(chosen ? chosen : 'B');
    // la captura no hace falta para medir el consumo
    cap.stg.reset(); cap.dup.reset(); cap.ctx.reset(); cap.dev.reset();
    if (!g_abort) TestConsumption();
    if (!g_abort) TestAdapters(logPath);

    Cleanup();
    SetCursorPos(cursor0.x, cursor0.y);
    Log("");
    Log("Fin%s.", g_abort ? " (interrumpido)" : "");
    return g_abort ? 2 : 0;
}

// --------- modo manual

static void UpdateBar() { if (g_bar) InvalidateRect(g_bar, nullptr, FALSE); }

static void OnHotkey(int id) {
    if (g_auto) return;
    switch (id) {
    case 1:  // Ctrl+Alt+D
        if (g_mouseMode) {
            g_prevFg = GetForegroundWindow();
            SetMouseMode(false);
            Log("modo dibujo");
        } else {
            SetMouseMode(true);
            if (GetForegroundWindow() == g_canvas && g_prevFg) SetForegroundWindow(g_prevFg);
            Log("modo ratón; foco devuelto a %s", Name(GetForegroundWindow()));
        }
        break;
    case 2: {  // Ctrl+Alt+Z
        if (g_zoomOn) {
            MagRestore();
            g_zoomOn = false;
        } else {
            POINT c;
            GetCursorPos(&c);
            int w = (int)(g_mon.right - g_mon.left), h = (int)(g_mon.bottom - g_mon.top);
            int x = std::clamp((int)(c.x - g_mon.left) - w / 4, 0, w / 2) + (int)g_mon.left;
            int y = std::clamp((int)(c.y - g_mon.top) - h / 4, 0, h / 2) + (int)g_mon.top;
            g_zoomOn = MagZoom(2.0f, x, y);
        }
        break;
    }
    case 3:  // Ctrl+Alt+V
        g_private = !g_private;
        Exclude(g_bar, g_private);
        Exclude(g_radial, g_private);
        break;
    case 4:  // Ctrl+Alt+Q
        g_abort = true;
        break;
    }
    UpdateBar();
}

static int RunManual() {
    if (!PickMonitor()) Log("Aviso: monitor pequeño; la disposición puede salirse");
    LogHeader("modo manual");
    static Gfx g;
    g_gfx = &g;
    Com<IDXGIAdapter1> ad;
    MinPowerAdapter(ad);
    if (!GfxInit(g, ad.get())) return 1;
    if (!LaunchDiana(false)) return 1;
    if (!CreatePrivateWindows()) return 1;
    g_nonRude = true;  // decisión de la prueba [7]
    if (!CanvasCreate(g_variant)) return 1;
    Log("Variante de clics: %c; NonRudeHWND puesto", g_variant);
    g_record = true;
    SetMouseMode(true);
    const struct { int id; UINT vk; const char* n; } hk[] = {{1, 'D', "Ctrl+Alt+D"}, {2, 'Z', "Ctrl+Alt+Z"}, {3, 'V', "Ctrl+Alt+V"}, {4, 'Q', "Ctrl+Alt+Q"}};
    for (auto& k : hk)
        if (!RegisterHotKey(nullptr, k.id, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, k.vk)) Log("Atajo %s ocupado (err %lu)", k.n, GetLastError());
    UpdateBar();
    while (!g_abort) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT);
        PumpNow();
    }
    for (auto& k : hk) UnregisterHotKey(nullptr, k.id);
    Cleanup();
    Log("Fin del modo manual.");
    return 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(OnCrash);
    g_mainThread = GetCurrentThreadId();
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int memIdx = -1;
    std::wstring logPath;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--auto") g_auto = true;
        else if (a == L"--diag") { g_auto = true; memIdx = -2; }
        else if (a == L"--capturas" && i + 1 < argc) g_outDir = argv[++i];
        else if (a == L"--variante" && i + 1 < argc) g_variant = (char)towupper(argv[++i][0]);
        else if (a == L"--mem" && i + 1 < argc) { memIdx = _wtoi(argv[++i]); g_auto = true; }
        else if (a == L"--informe" && i + 1 < argc) logPath = argv[++i];
    }
    if (logPath.empty()) {
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(nullptr, p, MAX_PATH);
        wcscpy(wcsrchr(p, L'\\') + 1, g_auto ? L"informe.txt" : L"manual.txt");
        logPath = p;
    }
    if (memIdx == -2) wcscpy(wcsrchr(logPath.data(), L'\\') + 1, L"diag.txt");
    if (memIdx < 0) { FILE* t = _wfopen(logPath.c_str(), L"w"); if (t) fclose(t); }  // vaciar
    g_log = _wfopen(logPath.c_str(), L"a");
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
    RegisterClasses();
    if (memIdx == -2) return RunDiag();
    if (memIdx >= 0) {
        PickMonitor();
        Com<IDXGIFactory1> f;
        CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)f.put());
        Com<IDXGIAdapter1> a;
        if (f && SUCCEEDED(f->EnumAdapters1(memIdx, a.put()))) {
            DXGI_ADAPTER_DESC1 d;
            a->GetDesc1(&d);
            Log("  Gráfica %d: %ls", memIdx, d.Description);
        }
        return RunMem((UINT)memIdx);
    }
    return g_auto ? RunAuto(logPath.c_str()) : RunManual();
}
