// Zoom en vivo: amplía la pantalla entera con la lupa de Windows (MagSetFullscreenTransform), así que lo de
// debajo sigue moviéndose, y los trazos y la censura se amplían con todo lo demás.
//
// La vista es la del zoom congelado (core/view.h), en píxeles del monitor. Windows amplía también el cursor, así
// que la vista sigue siempre su posición real (core::FollowCursor): el cursor se ve donde está, nunca fuera de la
// zona ampliada, y llevándolo a un borde se ve ese borde. La lupa solo vive mientras dura el zoom: se inicia al entrar y se suelta al salir,
// siempre con la pantalla de vuelta a 1x. Si la app falla, el filtro de excepciones también la devuelve a 1x.

#include <atomic>
#include <cmath>

#include "app/app.h"
#include "app/bar.h"
#include "app/canvas.h"
#include "app/gfx.h"
#include "app/text.h"

namespace {

using MagBoolFn = BOOL(WINAPI*)();
using MagSetFn = BOOL(WINAPI*)(float, int, int);
using MagGetFn = BOOL(WINAPI*)(float*, int*, int*);

struct Magnifier {
    MagBoolFn init = nullptr, uninit = nullptr;
    MagSetFn set = nullptr;
    MagGetFn get = nullptr;
    HMODULE module = nullptr;
};
Magnifier g_mag;
std::atomic<bool> g_magOn{false};  // hay una ampliación puesta: hay que devolverla a 1x

// No hay biblioteca de importación de Magnification.dll para x64: se carga a mano, y solo de System32.
bool LoadMagnifier() {
    if (g_mag.module) return true;
    HMODULE m = LoadLibraryExW(L"Magnification.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) {
        Log("No se pudo cargar Magnification.dll: %lu", GetLastError());
        return false;
    }
    g_mag.init = (MagBoolFn)(void*)GetProcAddress(m, "MagInitialize");
    g_mag.uninit = (MagBoolFn)(void*)GetProcAddress(m, "MagUninitialize");
    g_mag.set = (MagSetFn)(void*)GetProcAddress(m, "MagSetFullscreenTransform");
    g_mag.get = (MagGetFn)(void*)GetProcAddress(m, "MagGetFullscreenTransform");
    if (!g_mag.init || !g_mag.uninit || !g_mag.set) {
        Log("Magnification.dll no tiene las funciones de la lupa");
        FreeLibrary(m);
        g_mag = {};
        return false;
    }
    g_mag.module = m;
    return true;
}

// Fuera del zoom no queda nada de la lupa: ni iniciada ni cargada.
void UnloadMagnifier() {
    if (!g_mag.module) return;
    g_mag.uninit();
    FreeLibrary(g_mag.module);
    g_mag = {};
}

double Smooth(double t) { return t * t * (3 - 2 * t); }

}  // namespace

void ResetMagnifierNow() {
    // Desde cualquier sitio, también desde el filtro de excepciones: la pantalla no se puede quedar ampliada.
    if (g_magOn.exchange(false) && g_mag.set) g_mag.set(1.f, 0, 0);
}

bool MagnifierTransform(float* zoom, int* x, int* y) {
    if (!g_mag.get || !g_magOn) return false;
    return g_mag.get(zoom, x, y) != FALSE;
}

bool App::StartLiveZoom() {
    if (lz_.on || drag_ != Drag::None) return false;
    // La lupa de Windows y esta usan la misma ampliación: si está abierta, se pisarían.
    if (FindWindowW(L"MagUIClass", nullptr)) {
        Notify(Tx(S::LiveZoomBusy), 3500);
        return false;
    }
    if (!LoadMagnifier()) {
        Notify(Tx(S::LiveZoomFailed), 3000);
        return false;
    }
    if (!g_mag.init()) {
        Log("MagInitialize falló: %lu", GetLastError());
        FreeLibrary(g_mag.module);
        g_mag = {};
        Notify(Tx(S::LiveZoomFailed), 3000);
        return false;
    }
    POINT cur;
    GetCursorPos(&cur);
    Monitor* m = Drawing() ? MonitorFor(drawSurface_) : MonitorAt(cur);
    bool enteredDraw = false;
    if (m && !Drawing()) {
        EnterDraw(m->handle);
        enteredDraw = Drawing();
        m = enteredDraw ? MonitorFor(drawSurface_) : nullptr;
    }
    Canvas* c = m ? EnsureCanvas(*m) : nullptr;
    if (!c) {
        UnloadMagnifier();
        if (enteredDraw) LeaveDraw();
        return false;
    }
    if (editing_) FinishText();
    ClearSelection();
    lz_ = {};
    lz_.on = true;
    lz_.leavesDraw = enteredDraw;
    lz_.surface = m->surface;
    float z = core::kZoomStart;
    if (ReduceAnimations()) {
        SetLiveZoom(z);
    } else {
        lz_.fromZoom = 1;
        lz_.toZoom = z;
        AnimateLive(kZoomInSeconds);
    }
    UpdateCursor();
    if (bar_) bar_->Refresh();
    Log("Zoom en vivo (%dx%d)", c->Width(), c->Height());
    return true;
}

void App::StopLiveZoom(bool animate, bool leaveDraw) {
    if (!lz_.on) return;
    if (animate && !lz_.closing && !ReduceAnimations() && lz_.view.zoom > 1.001f) {
        lz_.closing = true;
        lz_.fromZoom = lz_.view.zoom;
        lz_.toZoom = 1;
        AnimateLive(kZoomOutSeconds);
        return;
    }
    StopTimer(hwnd_, kTimerLive);
    ResetMagnifierNow();
    UnloadMagnifier();
    bool leave = lz_.leavesDraw && leaveDraw;
    lz_ = {};
    if (leave && Drawing()) LeaveDraw();
    else UpdateCursor();
    if (bar_) bar_->Refresh();
    Log("Fin del zoom en vivo");
}

void App::AnimateLive(double seconds) {
    lz_.animStart = NowSeconds();
    lz_.animSeconds = seconds;
    lz_.animating = true;
    StartTimer(hwnd_, kTimerLive, 15);
    OnLiveTimer();
}

void App::OnLiveTimer() {
    if (!lz_.on || !lz_.animating || !CanvasFor(lz_.surface)) {
        StopTimer(hwnd_, kTimerLive);
        return;
    }
    double t = std::min(1.0, (NowSeconds() - lz_.animStart) / lz_.animSeconds);
    SetLiveZoom((float)(lz_.fromZoom + (lz_.toZoom - lz_.fromZoom) * Smooth(t)));
    if (t < 1) return;
    StopTimer(hwnd_, kTimerLive);
    lz_.animating = false;
    if (lz_.closing) StopLiveZoom(false);
}

void App::LiveFollow(Canvas* c, core::Pt p) {
    if (!lz_.on || lz_.animating || c->Surface() != lz_.surface) return;
    core::ZoomView v = core::FollowCursor(p, lz_.view.zoom, (float)c->Width(), (float)c->Height());
    if (std::fabs(v.offset.x - lz_.view.offset.x) < 0.5f && std::fabs(v.offset.y - lz_.view.offset.y) < 0.5f) return;
    lz_.view = v;
    ApplyLive();
}

void App::SetLiveZoom(float zoom) {
    // El punto bajo el cursor se queda quieto en la pantalla mientras cambia la ampliación.
    Canvas* c = CanvasFor(lz_.surface);
    if (!c) return;
    POINT cur;
    GetCursorPos(&cur);
    lz_.view = core::FollowCursor(c->ToLocal(cur), zoom, (float)c->Width(), (float)c->Height());
    ApplyLive();
}

void App::LiveWheel(int delta) {
    Canvas* c = CanvasFor(lz_.surface);
    if (!c || lz_.closing) return;
    float z = core::StepZoom(lz_.view.zoom, delta > 0 ? 1 : -1);
    if (std::fabs(z - lz_.view.zoom) < 1e-4f) return;
    StopTimer(hwnd_, kTimerLive);  // la rueda manda sobre la animación de entrada
    lz_.animating = false;
    SetLiveZoom(z);
}

void App::ApplyLive() {
    Monitor* m = MonitorFor(lz_.surface);
    if (!m || !g_mag.set) return;
    // La lupa recibe el punto del escritorio que queda en la esquina superior izquierda.
    int x = m->rect.left + (int)std::lround(lz_.view.offset.x);
    int y = m->rect.top + (int)std::lround(lz_.view.offset.y);
    g_magOn = true;
    if (!g_mag.set(lz_.view.zoom, x, y)) {
        Log("MagSetFullscreenTransform falló: %lu", GetLastError());
        StopLiveZoom(false);
    }
}
