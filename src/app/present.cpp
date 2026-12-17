// Presentar: zoom congelado, congelar la pantalla, pizarra con páginas, cuenta atrás, notas privadas,
// vista del espectador y sesiones.
#include <dwmapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/bar.h"
#include "app/canvas.h"
#include "app/gfx.h"
#include "app/mirror.h"
#include "app/radial.h"
#include "app/notes.h"
#include "app/render.h"
#include "app/text.h"
#include "app/viewer.h"
#include "core/session.h"

using core::Box;
using core::Pt;
using core::Stroke;

namespace {


// Captura de GDI en un mapa de bits propio: compone lo que se ve y deja fuera las ventanas privadas.
struct Shot {
    HBITMAP dib = nullptr;
    uint32_t* bits = nullptr;
    int w = 0, h = 0;
    ~Shot() {
        if (dib) DeleteObject(dib);
    }
    bool Grab(const RECT& r) {
        w = r.right - r.left;
        h = r.bottom - r.top;
        if (w <= 0 || h <= 0) return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
        bool ok = false;
        if (dib && mem) {
            HGDIOBJ old = SelectObject(mem, dib);
            ok = BitBlt(mem, 0, 0, w, h, screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
            SelectObject(mem, old);
        }
        ReleaseDC(nullptr, screen);
        if (mem) DeleteDC(mem);
        if (!ok) return false;
        GdiFlush();
        for (size_t i = 0, n = (size_t)w * h; i < n; ++i) bits[i] |= 0xFF000000;
        return true;
    }
};

core::ZoomView FitView(int fromW, int fromH, int toW, int toH) {
    // pantalla = escena * k + d  equivale a  (escena - offset) * zoom con zoom = k y offset = -d / k.
    core::ZoomView v;
    if (fromW <= 0 || fromH <= 0 || (fromW == toW && fromH == toH)) return v;
    float k = std::min((float)toW / fromW, (float)toH / fromH);
    v.zoom = k;
    v.offset = {-(toW - fromW * k) / 2 / k, -(toH - fromH * k) / 2 / k};
    return v;
}

// Diálogo de archivo de Windows encima del lienzo (si es su dueño, queda por encima aunque el lienzo sea
// «siempre visible»).
bool PickFile(HWND owner, bool save, bool png, std::wstring* path) {
    Com<IFileDialog> dlg;
    HRESULT hr = save ? CoCreateInstance(__uuidof(FileSaveDialog), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileDialog),
                                         (void**)dlg.put())
                      : CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileDialog),
                                         (void**)dlg.put());
    if (Failed(hr, "Diálogo de archivo")) return false;
    std::wstring name = Tx(png ? S::FilePng : S::FileSession);
    COMDLG_FILTERSPEC spec{name.c_str(), png ? L"*.png" : L"*.json"};
    dlg->SetFileTypes(1, &spec);
    dlg->SetDefaultExtension(png ? L"png" : L"json");
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    if (save) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t def[64];
        swprintf(def, 64, L"Pizarra %04d-%02d-%02d %02d.%02d.%ls", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                 png ? L"png" : L"json");
        dlg->SetFileName(def);
    }
    if (FAILED(dlg->Show(owner))) return false;  // cancelado
    Com<IShellItem> item;
    wchar_t* p = nullptr;
    if (FAILED(dlg->GetResult(item.put())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) || !p) return false;
    *path = p;
    CoTaskMemFree(p);
    return true;
}

}  // namespace

// ---------------------------------------------------------------- captura

void App::PrepareCapture(bool start) {
    // Lo pasajero no se queda en la imagen: capa del trazo en curso, láser, foco y cuenta atrás.
    if (start) {
        for (Monitor& m : monitors_)
            if (m.canvas) {
                m.canvas->ClearLive();
                m.canvas->SetClockVisible(false);
            }
        ClearLaserTrail();
        if (Canvas* f = CanvasFor(focusSurface_)) f->HideFocus();
        focusSurface_ = -1;
        g_gfx.Commit();
        DwmFlush();
        DwmFlush();
        return;
    }
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->SetClockVisible(true);
    if (focusOn_) FollowFocus();
    RenderOverlay();
}

bool App::CaptureMonitor(const RECT& r, std::vector<uint32_t>* px) {
    Shot s;
    if (!s.Grab(r)) return false;
    px->assign(s.bits, s.bits + (size_t)s.w * s.h);
    return true;
}

// ---------------------------------------------------------------- espacios

bool App::EnterSpace(Space sp, bool zoom, bool fromLive) {
    if (drag_ != Drag::None) return false;
    POINT cur;
    GetCursorPos(&cur);
    Monitor* m = Drawing() ? MonitorFor(drawSurface_) : MonitorAt(cur);
    if (!m) return false;
    if (dropSurface_ >= 0) {  // queda la salida animada de un zoom: se termina ya
        StopTimer(hwnd_, kTimerAnim);
        if (Canvas* d = CanvasFor(dropSurface_)) d->DropBackdrop();
        dropSurface_ = -1;
    }
    fromLive = fromLive && lz_.on && sp == Space::Frozen && zoom && !lz_.closing;
    // Del zoom en vivo a un espacio: la ampliación se quita y el espacio hereda si hay que volver al ratón.
    // Al congelarlo, la lupa sigue puesta hasta que la imagen está lista.
    if (lz_.on) {
        if (lz_.leavesDraw) spaceLeavesDraw_ = true;
        if (!fromLive) StopLiveZoom(false, false);
    }
    // Cambiar de un espacio a otro conserva si al final hay que volver al ratón.
    bool enteredDraw = spaceLeavesDraw_;
    if (space_ != Space::Screen) {
        spaceLeavesDraw_ = false;
        ExitSpace(false);
    }
    if (!Drawing()) {
        EnterDraw(m->handle);
        if (!Drawing()) return false;
        enteredDraw = true;
        m = MonitorFor(drawSurface_);
        if (!m) return false;
    }
    if (editing_) FinishText();
    ClearSelection();
    Canvas* c = EnsureCanvas(*m);
    if (!c) return false;
    int w = c->Width(), h = c->Height();
    if (sp == Space::Frozen) {
        // La imagen se toma antes de enseñar nada: así no se captura a sí misma.
        PrepareCapture(true);
        Shot shot;
        bool ok = shot.Grab(m->rect);
        // La tinta temporal ya está en la imagen; en la pantalla se retira (su reloj no sigue en otro espacio).
        DropTemporalInk();
        // Con la lupa puesta, la captura sale ya ampliada (como la ve Discord): la censura se lleva a esa imagen.
        core::ZoomView shotView = fromLive ? lz_.view : core::ZoomView{};
        std::vector<Stroke> censors;
        for (const Stroke& s : scene_.Strokes())
            if (s.surface == m->surface && s.tool == core::Tool::Censor) {
                Stroke t = s;
                for (Pt& p : t.pts) p = shotView.ToScreen(p);
                t.width *= shotView.zoom;
                t.border *= shotView.zoom;
                censors.push_back(t);
            }
        if (ok) ok = c->EnterSpace(0) && c->SetImage(shot.bits, shot.w, shot.h, censors);
        if (!ok && fromLive) {
            spaceLeavesDraw_ = false;  // se queda en el zoom en vivo, que ya sabe si hay que volver al ratón
            c->LeaveSpace();
            PrepareCapture(false);
            g_gfx.Commit();
            Notify(Tx(S::ZoomFailed), 3000);
            return false;
        }
        if (!ok) {
            c->LeaveSpace();
            PrepareCapture(false);
            g_gfx.Commit();
            Notify(Tx(S::ZoomFailed), 3000);
            if (enteredDraw) LeaveDraw();
            return false;
        }
        frozen_ = core::Scene();
        space_ = Space::Frozen;
        zoomMode_ = zoom;
        spaceSurface_ = m->surface;
        view_ = {};
        // Sitio real de la imagen: con la lupa, la zona [offset, offset + tamaño / zoom] del monitor.
        frozenHome_ = {};
        if (fromLive) frozenHome_ = {1 / shotView.zoom, Pt{} - shotView.offset * shotView.zoom};
        viewDirty_ = false;
        Pt local = c->ToLocal(cur);
        viewCursor_ = local;
        if (fromLive) {
            // La imagen ya ampliada, tal cual, y la lupa a 1x en el mismo fotograma: no se nota.
            c->SetImageView(view_, nullptr, 0);
            g_gfx.WaitFrame();
            g_gfx.Commit();
            ResetMagnifierNow();
            StopLiveZoom(false, false);
        } else if (zoom) {
            core::ZoomView from = view_;
            view_ = core::FollowCursor(local, core::kZoomStart, (float)w, (float)h);
            bool anim = !ReduceAnimations();
            c->SetImageView(view_, &from, anim ? kZoomInSeconds : 0);
            viewAnimating_ = anim;
            if (anim) StartTimer(hwnd_, kTimerAnim, (UINT)(kZoomInSeconds * 1000) + 10);
        }
        c->SetView(view_);
        PrepareCapture(false);
        Log("%s (%dx%d)", fromLive ? "Zoom en vivo congelado" : zoom ? "Zoom congelado" : "Pantalla congelada", w, h);
    } else {
        DropTemporalInk();
        if (!c->EnterSpace(page_)) {
            c->LeaveSpace();
            if (enteredDraw) LeaveDraw();
            return false;
        }
        space_ = Space::Board;
        spaceSurface_ = m->surface;
        if (!board_.HasStrokes(page_) && board_.MaxSurface() < 0) {
            boardW_ = w;  // pizarra vacía: se dibuja a la medida de este monitor
            boardH_ = h;
        }
        pages_ = std::max(pages_, board_.MaxSurface() + 1);
        page_ = std::clamp(page_, 0, pages_ - 1);
        c->SetSpaceSurface(page_);
        view_ = FitView(boardW_, boardH_, w, h);
        c->SetView(view_);
        ApplyBoardBackground(c);
        c->RedrawAll(board_);
        Notify(Fmt(S::BoardPage, std::to_wstring(page_ + 1) + L"/" + std::to_wstring(pages_)), 1800);
        Log("Pizarra (página %d de %d)", page_ + 1, pages_);
    }
    spaceLeavesDraw_ = enteredDraw;
    RenderOverlay();
    UpdateCursor();
    g_gfx.Commit();
    if (bar_) {
        bar_->RaiseAll();
        bar_->Refresh();
    }
    return true;
}

void App::DropTemporalInk() {
    if (!Sc().HasTemporal()) return;
    std::vector<core::Change> ch;
    Sc().ExpireTemporal(&ch);
    for (Monitor& m : monitors_)
        if (m.canvas) {
            m.canvas->ClearTemporal();
            m.canvas->ResetTemporalOpacity();
        }
    ink_.Reset();
    fading_ = false;
    StopTimer(hwnd_, kTimerInk);
    KeepGeometryOf(Sc().Strokes());
}

void App::LeaveSpace() { ExitSpace(true); }

void App::TrimGraphics() {
    // El controlador se queda la memoria con la que subió la imagen: se le pide que la devuelva.
    g_gfx.Commit();
    g_gfx.Trim();
}

void App::ExitSpace(bool animate) {
    if (space_ == Space::Screen) return;
    if (drag_ != Drag::None && dragCanvas_) PointerUp(dragCanvas_);
    if (editing_) FinishText();
    ClearSelection();
    DropTemporalInk();
    StopTimer(hwnd_, kTimerView);
    StopTimer(hwnd_, kTimerAnim);
    viewAnimating_ = false;
    viewDirty_ = false;
    Canvas* c = CanvasFor(spaceSurface_);
    bool was = space_ == Space::Frozen;
    core::ZoomView home = frozenHome_;
    frozenHome_ = {};
    bool zoomed = was && zoomMode_ &&
                  (std::fabs(view_.zoom - home.zoom) > 1e-3f || std::fabs(view_.offset.x - home.offset.x) > 0.01f ||
                   std::fabs(view_.offset.y - home.offset.y) > 0.01f);
    space_ = Space::Screen;
    zoomMode_ = false;
    if (c) {
        if (animate && zoomed && !ReduceAnimations()) {
            // Los trazos del zoom se descartan ya; la imagen vuelve a su tamaño y luego se quita.
            core::ZoomView from = view_;
            c->LeaveSpace(true);
            c->SetImageView(home, &from, kZoomOutSeconds);
            dropSurface_ = spaceSurface_;
            StartTimer(hwnd_, kTimerAnim, (UINT)(kZoomOutSeconds * 1000) + 10);
        } else {
            c->LeaveSpace();
        }
    }
    if (was) {
        frozen_ = core::Scene();  // lo dibujado sobre la imagen congelada no se guarda
        if (dropSurface_ < 0) TrimGraphics();
    }
    spaceSurface_ = -1;
    view_ = {};
    KeepGeometryOf(scene_.Strokes());
    if (bar_) bar_->Refresh();
    bool leave = spaceLeavesDraw_;
    spaceLeavesDraw_ = false;
    if (leave) {
        LeaveDraw();
    } else {
        RenderOverlay();
        UpdateCursor();
    }
    ReleaseIdleCanvases();
    g_gfx.Commit();
    Log("Vuelta a la pantalla");
}

void App::ToggleZoom() {
    // El atajo y «Más» → «Zoom»: zoom en vivo. Con la pantalla congelada, el zoom es sobre esa imagen.
    if (lz_.on) {
        StopLiveZoom(true);
        return;
    }
    if (space_ == Space::Frozen) {
        ToggleFrozenZoom();
        return;
    }
    if (space_ != Space::Screen) {  // desde la pizarra: se cierra y se amplía la pantalla
        bool leaves = spaceLeavesDraw_;
        spaceLeavesDraw_ = false;
        ExitSpace(false);
        if (StartLiveZoom()) lz_.leavesDraw = lz_.leavesDraw || leaves;
        else if (leaves) LeaveDraw();
        return;
    }
    StartLiveZoom();
}

void App::ToggleFrozenZoom() {
    if (Zooming()) {
        LeaveSpace();
        return;
    }
    if (FrozenStill()) {  // de congelar a zoom con la misma imagen
        Canvas* c = CanvasFor(spaceSurface_);
        if (!c || drag_ != Drag::None) return;
        POINT cur;
        GetCursorPos(&cur);
        Pt local = c->ToLocal(cur);
        core::ZoomView from = view_;
        zoomMode_ = true;
        view_ = core::FollowCursor(local, core::kZoomStart, (float)c->Width(), (float)c->Height());
        viewCursor_ = local;
        bool anim = !ReduceAnimations();
        c->SetImageView(view_, &from, anim ? kZoomInSeconds : 0);
        viewAnimating_ = anim;
        if (anim) StartTimer(hwnd_, kTimerAnim, (UINT)(kZoomInSeconds * 1000) + 10);
        ClearSelection();
        c->SetView(view_);
        c->RedrawAll(frozen_);
        g_gfx.Commit();
        if (bar_) bar_->Refresh();
        return;
    }
    EnterSpace(Space::Frozen, true);
}

void App::ToggleFreeze() {
    if (space_ == Space::Frozen) LeaveSpace();
    else EnterSpace(Space::Frozen, false);
}

void App::ToggleBoard() {
    if (space_ == Space::Board) LeaveSpace();
    else EnterSpace(Space::Board, false);
}

void App::OnAnimTimer() {
    StopTimer(hwnd_, kTimerAnim);
    if (dropSurface_ >= 0) {  // terminó la salida del zoom: fuera la imagen
        if (Canvas* c = CanvasFor(dropSurface_)) c->DropBackdrop();
        dropSurface_ = -1;
        ReleaseIdleCanvases();
        g_gfx.Commit();
        TrimGraphics();
    }
    if (viewAnimating_) {
        viewAnimating_ = false;
        // El cursor pudo moverse durante la animación: se sigue desde donde está, sin saltos.
        if (Canvas* c = CanvasFor(spaceSurface_)) {
            POINT cur;
            GetCursorPos(&cur);
            viewCursor_ = c->ToLocal(cur);
        }
    }
}

void App::FollowZoom(Canvas* c, Pt screen) {
    if (viewAnimating_ || drag_ != Drag::None) return;
    core::ZoomView v = core::FollowCursorFrom(view_, viewCursor_, screen, (float)c->Width(), (float)c->Height());
    viewCursor_ = screen;
    if (std::fabs(v.offset.x - view_.offset.x) < 0.01f && std::fabs(v.offset.y - view_.offset.y) < 0.01f) return;
    view_ = v;
    viewDirty_ = true;
    RenderSpace();
}

void App::ZoomWheel(int delta) {
    Canvas* c = CanvasFor(spaceSurface_);
    if (!c || drag_ != Drag::None) return;
    POINT cur;
    GetCursorPos(&cur);
    Pt local = c->ToLocal(cur);
    float z = core::StepZoom(view_.zoom, delta > 0 ? 1 : -1);
    if (std::fabs(z - view_.zoom) < 1e-4f) return;
    StopTimer(hwnd_, kTimerAnim);  // la rueda manda sobre la animación de entrada
    viewAnimating_ = false;
    view_ = core::ZoomAt(view_, local, z, (float)c->Width(), (float)c->Height());
    viewCursor_ = local;
    viewDirty_ = true;
    viewAt_ = 0;  // sin esperar: la rueda se nota al momento
    RenderSpace();
}

void App::RenderSpace() {
    if (!viewDirty_ || space_ != Space::Frozen) return;
    double now = NowSeconds();
    if (now - viewAt_ < kFrameSeconds) {  // como mucho un pintado por fotograma
        StartTimer(hwnd_, kTimerView, (UINT)std::ceil((kFrameSeconds - (now - viewAt_)) * 1000));
        return;
    }
    StopTimer(hwnd_, kTimerView);
    viewAt_ = now;
    viewDirty_ = false;
    Canvas* c = CanvasFor(spaceSurface_);
    if (!c) return;
    c->SetImageView(view_, nullptr, 0);
    c->SetView(view_);
    if (frozen_.HasStrokes(0)) c->RedrawAll(frozen_);
    RenderOverlay();
    g_gfx.Commit();
}

// ---------------------------------------------------------------- pizarra

void App::ApplyBoardBackground(Canvas* c) {
    float k = core::ScaleTo720(c->Width(), c->Height());
    uint32_t bg, grid;
    switch (boardStyle_) {
    case BoardStyle::Light: bg = 0xFFF4F4EF; grid = 0x22000000; break;
    case BoardStyle::Translucent: bg = 0xC0141518; grid = 0x2AFFFFFF; break;
    default: bg = 0xFF1C1E21; grid = 0x1EFFFFFF; break;
    }
    // Cuadros de 40 px a 720p y líneas de un píxel (más en monitores muy densos).
    c->SetBoard(bg, grid, boardGrid_ ? 40 / k : 0, std::floor(1 / k + 0.25f));
}

void App::SetBoardStyle(BoardStyle s) {
    boardStyle_ = s;
    if (space_ == Space::Board)
        if (Canvas* c = CanvasFor(spaceSurface_)) {
            ApplyBoardBackground(c);
            g_gfx.Commit();
        }
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetBoardGrid(bool on) {
    boardGrid_ = on;
    SetBoardStyle(boardStyle_);
}

void App::ShowPage(int page) {
    Canvas* c = CanvasFor(spaceSurface_);
    if (space_ != Space::Board || !c || drag_ != Drag::None) return;
    if (editing_) FinishText();
    ClearSelection();
    DropTemporalInk();
    page_ = std::max(0, page);
    pages_ = std::max({pages_, page_ + 1, board_.MaxSurface() + 1});
    c->SetSpaceSurface(page_);
    c->RedrawAll(board_);
    g_gfx.Commit();
    Notify(Fmt(S::BoardPage, std::to_wstring(page_ + 1) + L"/" + std::to_wstring(pages_)), 1500);
    if (bar_) bar_->Refresh();
}

void App::NextPage() {
    // Después de la última hay una nueva, salvo que la última siga vacía.
    if (page_ + 1 >= pages_ && !board_.HasStrokes(page_)) {
        Notify(Fmt(S::BoardPage, std::to_wstring(page_ + 1) + L"/" + std::to_wstring(pages_)), 1500);
        return;
    }
    ShowPage(page_ + 1);
}

void App::PrevPage() {
    if (page_ > 0) ShowPage(page_ - 1);
}

void App::FollowHistoryPage(const std::vector<core::Change>& ch) {
    // Deshacer algo de otra página la enseña: nada cambia sin verse.
    if (space_ != Space::Board || ch.empty()) return;
    for (const core::Change& c : ch)
        if (c.surface == page_) return;
    ShowPage(ch.front().surface);
}

// ---------------------------------------------------------------- cuenta atrás

void App::StartCountdown(int seconds) {
    StopCountdown();
    POINT cur;
    GetCursorPos(&cur);
    Monitor* m = Drawing() ? MonitorFor(drawSurface_) : MonitorAt(cur);
    if (!m || !EnsureCanvas(*m)) return;
    clockSurface_ = m->surface;
    clockEnd_ = NowSeconds() + seconds;
    clockShown_ = -1;
    clockDone_ = false;
    Log("Cuenta atrás de %d s", seconds);
    RenderClock();
    if (bar_) bar_->Refresh();
}

void App::StopCountdown() {
    StopTimer(hwnd_, kTimerClock);
    if (clockSurface_ < 0) return;
    if (Canvas* c = CanvasFor(clockSurface_)) c->ClearClock();
    clockSurface_ = -1;
    clockShown_ = -1;
    clockDrawn_ = {};
    clockDone_ = false;
    ReleaseIdleCanvases();
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
}

void App::RenderClock() {
    Canvas* c = CanvasFor(clockSurface_);
    if (!c) {
        StopCountdown();
        return;
    }
    double now = NowSeconds();
    int left = core::SecondsLeft(clockEnd_, now);
    if (left != clockShown_) {
        float k = core::ScaleTo720(c->Width(), c->Height());
        Stroke t;
        t.tool = core::Tool::Text;
        t.text = core::FormatClock(left);
        t.color = left == 0 ? 0xFFFFD60A : 0xFFFFFFFF;
        t.mono = true;  // las cifras no bailan al cambiar
        t.fontSize = 54 / k;
        t.border = core::BorderPx(core::WidthPx(6, c->Width(), c->Height()), c->Width(), c->Height());
        t.pts = {{0, 0}};
        MeasureText(t);
        float margin = 22 / k;
        t.pts[0] = {std::round(c->Width() - margin - t.textW), std::round(margin)};
        Box nb = core::Inflate(core::StrokeBounds(t), 4);
        Box dirty = core::Union(clockDrawn_, nb);
        c->DrawClock(dirty, [&](ID2D1DeviceContext* dc) { DrawStroke(dc, t); });
        clockDrawn_ = nb;
        clockShown_ = left;
        g_gfx.Commit();
    }
    if (left > 0) {
        // Siguiente cambio de cifra: cuando lo que queda baje de left - 1.
        double next = (clockEnd_ - now) - (left - 1);
        StartTimer(hwnd_, kTimerClock, (UINT)std::max(1.0, std::ceil(next * 1000)) + 2);
    } else if (!clockDone_) {
        clockDone_ = true;
        if (!ReduceAnimations()) c->BlinkClock(2.4);  // DWM hace el parpadeo
        g_gfx.Commit();
        StartTimer(hwnd_, kTimerClock, 2600);
        Log("Cuenta atrás terminada");
    } else {
        StopCountdown();
    }
}

void App::OnClockTimer() {
    StopTimer(hwnd_, kTimerClock);
    RenderClock();
}

bool App::ClockHit(Canvas* c, Pt screen) const {
    return clockSurface_ >= 0 && c && c->Surface() == clockSurface_ && !clockDrawn_.Empty() &&
           screen.x >= clockDrawn_.l && screen.x <= clockDrawn_.r && screen.y >= clockDrawn_.t && screen.y <= clockDrawn_.b;
}

// ---------------------------------------------------------------- notas y vista del espectador

bool App::NotesVisible() const { return notes_ && notes_->Visible(); }
bool App::ViewerVisible() const { return viewer_ && viewer_->Visible(); }

void App::ToggleNotes() {
    if (!notes_) notes_ = std::make_unique<Notes>();
    if (!notes_->Toggle(NotesPath(), HotkeyText(HotkeyId::Notes))) {
        notes_.reset();
        Notify(Tx(S::PrivateFailed), 6000);
    }
    if (notes_ && !notes_->Exists()) notes_.reset();  // cerrada: se libera
    if (bar_) bar_->Refresh();
}

void App::NotesClosed() {
    notes_.reset();
    if (bar_) bar_->Refresh();
}

void App::ToggleViewer() {
    if (viewer_) {
        viewer_.reset();  // al cerrarla se va su temporizador y su imagen
        if (bar_) bar_->Refresh();
        return;
    }
    POINT cur;
    GetCursorPos(&cur);
    viewer_ = std::make_unique<Viewer>();
    if (!viewer_->Open(MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST))) {
        viewer_.reset();
        Notify(Tx(S::PrivateFailed), 6000);
    }
    if (bar_) bar_->Refresh();
}

void App::ViewerClosed() {
    viewer_.reset();
    if (bar_) bar_->Refresh();
}

// ---------------------------------------------------------------- sesiones

HWND App::DialogOwner() {
    // Con el lienzo de dueño, el diálogo sale por encima de la pizarra o del zoom.
    if (Canvas* c = Drawing() ? CanvasFor(drawSurface_) : nullptr) return c->Hwnd();
    return hwnd_;
}

void App::SaveSession() {
    if (drag_ != Drag::None) return;
    if (editing_) FinishText();
    std::wstring path;
    if (!PickFile(DialogOwner(), true, false, &path)) return;
    Notify(Tx(SaveSessionTo(path) ? S::SessionSaved : S::SessionSaveFailed), 2500);
}

void App::OpenSession() {
    if (drag_ != Drag::None) return;
    if (editing_) FinishText();
    std::wstring path;
    if (!PickFile(DialogOwner(), false, false, &path)) return;
    int skipped = 0;
    if (!OpenSessionFrom(path, &skipped)) Notify(Tx(S::SessionOpenFailed), 4000);
    else if (skipped > 0) Notify(Fmt(S::SessionSkipped, std::to_wstring(skipped)), 4000);
    else Notify(Tx(S::SessionOpened), 2500);
}

void App::SavePng() {
    if (drag_ != Drag::None) return;
    HMONITOR mon;
    if (Monitor* m = Drawing() ? MonitorFor(drawSurface_) : nullptr) {
        mon = m->handle;
    } else {
        POINT p;
        GetCursorPos(&p);
        mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    }
    std::wstring path;
    if (!PickFile(DialogOwner(), true, true, &path)) return;
    // El diálogo ya se ha cerrado; se captura el monitor que estaba en uso.
    pngMonitor_ = mon;
    Notify(Tx(SavePngTo(path) ? S::PngSaved : S::PngFailed), 2500);
    pngMonitor_ = nullptr;
}

bool App::SavePngTo(const std::wstring& path) {
    HMONITOR mon = pngMonitor_;
    if (!mon) {
        POINT p;
        GetCursorPos(&p);
        mon = Drawing() && MonitorFor(drawSurface_) ? MonitorFor(drawSurface_)->handle : MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    PrepareCapture(true);
    std::vector<uint32_t> px;
    bool ok = CaptureMonitor(mi.rcMonitor, &px);
    PrepareCapture(false);
    g_gfx.Commit();
    std::vector<uint8_t> png;
    int w = mi.rcMonitor.right - mi.rcMonitor.left, h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    ok = ok && EncodePng(px.data(), w, h, &png);
    px.clear();
    px.shrink_to_fit();
    ok = ok && WriteFileUtf8(path, std::string(png.begin(), png.end()));
    Log(ok ? "Imagen guardada (%dx%d)" : "No se pudo guardar la imagen (%dx%d)", w, h);
    return ok;
}

bool App::SaveSessionTo(const std::wstring& path) {
    core::Session s;
    for (const Monitor& m : monitors_)
        s.monitors.push_back({m.surface, ToUtf8(m.device), m.rect.right - m.rect.left, m.rect.bottom - m.rect.top});
    for (const Stroke& st : scene_.Strokes())
        if (!st.temporal && MonitorFor(st.surface)) s.screen.push_back(st);
    for (const Stroke& st : board_.Strokes())
        if (!st.temporal) s.board.push_back(st);
    s.pages = pages_;
    s.boardW = boardW_;
    s.boardH = boardH_;
    bool ok = WriteFileUtf8(path, core::SessionToJson(s));
    Log(ok ? "Sesión guardada (%zu trazos, %zu en la pizarra)" : "No se pudo guardar la sesión (%zu, %zu)", s.screen.size(),
        s.board.size());
    return ok;
}

bool App::OpenSessionFrom(const std::wstring& path, int* skipped) {
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) || fa.nFileSizeHigh || fa.nFileSizeLow > (64u << 20)) {
        Log("Sesión no abierta: archivo inexistente o de más de 64 MB");
        return false;
    }
    std::string text;
    if (!ReadFileUtf8(path, &text)) return false;
    core::Session s;
    std::string err;
    int bad = 0;
    if (!core::SessionFromJson(text, &s, &err, &bad)) {
        Log("Sesión no abierta: %s", err.c_str());  // solo la causa y la posición: nada del contenido
        return false;
    }
    bool wasBoard = space_ == Space::Board;
    if (space_ != Space::Screen) ExitSpace(false);
    ClearSelection();
    std::vector<core::SessionMonitor> now;
    for (const Monitor& m : monitors_)
        now.push_back({m.surface, ToUtf8(m.device), m.rect.right - m.rect.left, m.rect.bottom - m.rect.top});
    std::vector<Stroke> screen;
    for (Stroke st : s.screen) {
        int idx = -1;
        for (size_t i = 0; i < s.monitors.size(); ++i)
            if (s.monitors[i].id == st.surface) idx = (int)i;
        int target = idx >= 0 ? core::MatchMonitor(s.monitors[idx], idx, now) : -1;
        if (target < 0) {
            ++bad;
            continue;
        }
        core::FitStroke(st, s.monitors[idx].w, s.monitors[idx].h, now[target].w, now[target].h);
        st.surface = now[target].id;
        if (st.tool == core::Tool::Text) MeasureText(st);
        screen.push_back(std::move(st));
    }
    // La censura que haya ahora en pantalla se queda: tapa lo que se ve ahora.
    std::vector<core::Change> ch;
    scene_.LoadStrokes(std::move(screen), true, &ch);
    Apply(ch);
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->RedrawAll(scene_);
    std::vector<Stroke> board = s.board;
    for (Stroke& st : board)
        if (st.tool == core::Tool::Text) MeasureText(st);
    board_ = core::Scene();
    board_.LoadStrokes(std::move(board), false, nullptr);
    pages_ = std::max(1, s.pages);
    page_ = 0;
    boardW_ = s.boardW;
    boardH_ = s.boardH;
    if (skipped) *skipped = bad;
    AfterHistoryChange();
    Log("Sesión abierta (%zu trazos, %zu en la pizarra, %d omitidos)", s.screen.size(), s.board.size(), bad);
    if (wasBoard) EnterSpace(Space::Board, false);
    return true;
}

// ---------------------------------------------------------------- ventana espejo

bool App::MirrorVisible() const { return mirror_ && mirror_->Visible(); }

Canvas* App::CanvasOn(HMONITOR h, int* surface) {
    for (Monitor& m : monitors_)
        if (m.handle == h) {
            *surface = m.surface;
            return EnsureCanvas(m);
        }
    return nullptr;
}

void App::ToggleMirror() {
    if (mirror_ || mirrorPick_) {
        if (mirrorPick_) EndMirrorPick();
        mirror_.reset();
        ReleaseIdleCanvases();
        g_gfx.Commit();
        if (bar_) bar_->Refresh();
        return;
    }
    // Se elige con un clic en modo dibujo (el clic no llega a la ventana); un marco privado enseña cuál.
    if (space_ != Space::Screen) LeaveSpace();
    pickLeavesDraw_ = !Drawing();
    if (!Drawing()) ToggleDraw();
    if (!Drawing()) return;
    if (editing_) FinishText();
    ClearSelection();
    mirrorPick_ = true;
    UpdateCursor();
    Notify(Tx(S::MirrorPick), 4000);
    if (bar_) bar_->Refresh();
}

void App::EndMirrorPick() {
    mirrorPick_ = false;
    if (cropFrame_) cropFrame_->Hide();
    UpdateCursor();
    if (pickLeavesDraw_ && Drawing()) LeaveDraw();
    pickLeavesDraw_ = false;
}

HWND App::WindowAt(POINT p) const {
    // La primera ventana de verdad bajo el punto, de arriba abajo: ni las de Pizarra, ni ocultas, ni el escritorio.
    struct Find {
        POINT p;
        HWND found;
    } f{p, nullptr};
    EnumWindows(
        [](HWND h, LPARAM l) -> BOOL {
            auto* f = (Find*)l;
            if (!IsWindowVisible(h) || IsIconic(h)) return TRUE;
            if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) return TRUE;  // capas que no reciben clics
            BOOL cloaked = FALSE;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            if (cloaked) return TRUE;
            wchar_t cls[64] = L"";
            GetClassNameW(h, cls, 64);
            static const wchar_t* const skip[] = {L"PizarraLienzo",    L"PizarraPanel",     L"PizarraNotas",
                                                  L"PizarraEspectador", L"PizarraPrincipal", L"PizarraEspejo",
                                                  L"Progman",          L"WorkerW",          L"Shell_TrayWnd",
                                                  L"Shell_SecondaryTrayWnd"};
            for (const wchar_t* s : skip)
                if (!wcscmp(cls, s)) return TRUE;
            RECT r{};
            if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
            if (!PtInRect(&r, f->p)) return TRUE;
            f->found = h;
            return FALSE;
        },
        (LPARAM)&f);
    return f.found;
}

bool App::OpenMirror(HWND source) {
    mirror_.reset();
    mirror_ = std::make_unique<Mirror>();  // antes de abrirla: los lienzos ya saben qué monitor se refleja
    if (!mirror_->Open(source)) {
        mirror_.reset();
        Notify(Tx(S::ZoomFailed), 4000);
        ReleaseIdleCanvases();
        return false;
    }
    Notify(Tx(S::MirrorOpened), 7000);
    if (bar_) bar_->Refresh();
    return true;
}

void App::MirrorClosed() {
    mirror_.reset();
    ReleaseIdleCanvases();
    g_gfx.Commit();
    if (bar_) bar_->Refresh();
}

void App::MirrorSourceClosed() {
    if (!mirror_) return;
    Notify(Tx(S::MirrorSourceGone), 5000);
    PostMessageW(hwnd_, WM_APP_CLOSED, 3, 0);  // fuera del aviso de Windows
}
