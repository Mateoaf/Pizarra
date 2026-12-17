// Entrada sobre el lienzo y herramientas: trazos, selección, borrador, texto, láser, foco, copiar,
// tinta temporal e historial.
#include "app/app.h"

#include <dwmapi.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>

#include "app/bar.h"
#include "app/canvas.h"
#include "app/gfx.h"
#include "app/icons.h"
#include "app/mirror.h"
#include "app/panel.h"
#include "app/radial.h"
#include "app/render.h"
#include "app/text.h"
#include "core/keys.h"
#include "core/pressure.h"

using core::Box;
using core::Pt;
using core::Stroke;

namespace {

bool ShiftDown() { return GetKeyState(VK_SHIFT) < 0; }
bool CtrlDown() { return GetKeyState(VK_CONTROL) < 0; }
bool Inside(Box b, Pt p) { return p.x >= b.l && p.x <= b.r && p.y >= b.t && p.y <= b.b; }

// Lo que dura un clic de selección sin moverse, en píxeles.
constexpr float kClickSlop = 3;

}  // namespace

// ---------------------------------------------------------------- herramientas y opciones

void App::SetTool(core::Tool t, bool fromUi) {
    if (t == core::Tool::Focus) {  // el foco no es una herramienta de trazo: se pone y se quita encima de todo
        SetFocus(!focusOn_);
        return;
    }
    if (editing_ && t != core::Tool::Text) FinishText();
    if (t != core::Tool::Select) ClearSelection();
    if (t != core::Tool::Laser) ClearLaserTrail();
    cropArmed_ = false;
    tool_ = t;
    if (fromUi && !Drawing()) ToggleDraw();  // elegir herramienta en la barra es querer dibujar
    UpdateCursor();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetColor(int i, bool fromUi) {
    colorIndex_ = std::clamp(i, 0, 5);
    if (!selected_.empty()) RecolorSelection();
    if (editing_) {
        text_.color = Color();
        RenderOverlay();
        g_gfx.Commit();
    }
    if (fromUi && !Drawing()) ToggleDraw();
    UpdateCursor();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetWidth(int ref) {
    int w = std::clamp(ref, 2, 16);
    if (w == widthRef_) return;
    widthRef_ = w;
    if (editing_) {
        text_.fontSize = FontPxFor(textCanvas_ ? textCanvas_->Surface() : text_.surface) * SceneScale(textCanvas_);
        RenderOverlay();
        g_gfx.Commit();
    }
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

void App::SetTextMono(bool on) {
    textMono_ = on;
    if (editing_) {
        text_.mono = on;
        RenderOverlay();
        g_gfx.Commit();
    }
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetTextBackground(bool on) {
    textBackground_ = on;
    if (editing_) {
        text_.background = on;
        RenderOverlay();
        g_gfx.Commit();
    }
    SaveSettings();
    if (bar_) bar_->Refresh();
}

float App::FontPxFor(int surface) const {
    for (const Monitor& m : monitors_)
        if (m.surface == surface)
            return TextSizeRef(widthRef_) / core::ScaleTo720(m.rect.right - m.rect.left, m.rect.bottom - m.rect.top);
    return TextSizeRef(widthRef_) * 1.5f;
}

void App::Wheel(int delta) {
    if (lz_.on) {  // en el zoom en vivo solo se amplía
        LiveWheel(delta);
        return;
    }
    // En el zoom la rueda amplía; con Ctrl, cambia el grosor como siempre.
    if (Zooming() && !CtrlDown()) {
        ZoomWheel(delta);
        return;
    }
    if (focusOn_ && !CtrlDown()) {  // con el foco puesto, la rueda cambia su tamaño
        focusSizeRef_ = std::clamp(focusSizeRef_ + (delta > 0 ? 20 : -20), 80, 600);
        UpdateFocusShape();
        SaveSettings();
        return;
    }
    SetWidth(widthRef_ + (delta > 0 ? 1 : -1));
}

// ---------------------------------------------------------------- historial

void App::Apply(const std::vector<core::Change>& changes) {
    if (space_ != Space::Screen) {
        // En un espacio, todo se ve en su lienzo; las otras páginas no se pintan.
        if (Canvas* c = CanvasFor(spaceSurface_))
            for (const core::Change& ch : changes)
                if (ch.surface == SceneSurface(c)) c->Redraw(ch.layer, ch.box, Sc());
        KeepGeometryOf(Sc().Strokes());
        return;
    }
    for (const core::Change& ch : changes) {
        Monitor* m = MonitorFor(ch.surface);
        if (!m) continue;  // monitor desconectado
        if (!m->canvas) {
            EnsureCanvas(*m);  // lo pinta todo
            continue;
        }
        m->canvas->Redraw(ch.layer, ch.box, scene_);
    }
    KeepGeometryOf(scene_.Strokes());
    ReleaseIdleCanvases();
}

int App::SceneSurface(Canvas* c) const {
    if (space_ != Space::Screen && c && c->Surface() == spaceSurface_) return space_ == Space::Board ? page_ : 0;
    return c ? c->Surface() : -1;
}

Canvas* App::SceneCanvas(int sceneSurface) {
    if (space_ == Space::Screen) return CanvasFor(sceneSurface);
    Canvas* c = CanvasFor(spaceSurface_);
    return c && SceneSurface(c) == sceneSurface ? c : nullptr;
}

float App::SceneScale(Canvas* c) const { return c && c->InSpace() ? 1 / c->View().zoom : 1.f; }

Pt App::ToScene(Canvas* c, Pt screen) const { return c && c->InSpace() ? c->View().ToImage(screen) : screen; }

void App::AfterHistoryChange() {
    // La selección solo conserva lo que sigue existiendo.
    size_t n = selected_.size();
    selected_.erase(std::remove_if(selected_.begin(), selected_.end(), [&](uint32_t id) { return !Sc().Find(id); }),
                    selected_.end());
    if (selected_.size() != n || !selected_.empty()) RenderOverlay();
    if (!Sc().HasTemporal() && ink_.At(NowSeconds()) != core::InkFade::Phase::Idle && drag_ != Drag::Stroke &&
        !editing_) {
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
    if (drag_ != Drag::None) return;
    if (editing_) FinishText();
    std::vector<core::Change> ch;
    if (Sc().Undo(&ch)) {
        FollowHistoryPage(ch);
        Apply(ch);
    }
    AfterHistoryChange();
}

void App::Redo() {
    if (drag_ != Drag::None) return;
    if (editing_) FinishText();
    std::vector<core::Change> ch;
    if (Sc().Redo(&ch)) {
        FollowHistoryPage(ch);
        Apply(ch);
    }
    AfterHistoryChange();
}

void App::ClearAll() {
    if (drag_ != Drag::None) return;
    if (editing_) FinishText();
    ClearSelection();
    // En la pizarra, «Borrar todo» es la página que se ve: las demás y la pantalla no se tocan.
    int only = space_ == Space::Board ? page_ : -1;
    int censors = Sc().CountCensors(only);
    std::vector<core::Change> ch;
    // Las censuras no se van con «Borrar todo» sin confirmarlo.
    if (Sc().ClearAll(&ch, false, only)) Apply(ch);
    AfterHistoryChange();
    if (censors > 0 && bar_) bar_->AskCensors(censors);
}

void App::ConfirmClearCensors(bool remove) {
    if (!remove || drag_ != Drag::None) return;
    ClearSelection();
    std::vector<core::Change> ch;
    if (Sc().ClearAll(&ch, true, space_ == Space::Board ? page_ : -1)) Apply(ch);
    AfterHistoryChange();
}

bool App::CensorPromptVisible() const { return bar_ && bar_->confirm.Visible(); }

uint32_t App::AddStrokeForTest(int surface, Stroke s) {
    if (space_ == Space::Screen && !MonitorFor(surface)) return 0;
    s.surface = surface;
    if (s.tool == core::Tool::Text) MeasureText(s);
    std::vector<core::Change> ch;
    uint32_t id = Sc().Add(std::move(s), &ch);
    Apply(ch);
    if (Sc().HasTemporal()) {
        ink_.StrokeEnded(NowSeconds());
        ScheduleInk();
    }
    AfterHistoryChange();
    return id;
}

bool App::SelectForTest(std::vector<uint32_t> ids, int surface) {
    selected_ = std::move(ids);
    selSurface_ = surface;
    RenderOverlay();
    g_gfx.Commit();
    return !selected_.empty();
}

bool App::MoveSelectionForTest(Pt d) {
    std::vector<Stroke> moved;
    for (uint32_t id : selected_)
        if (const Stroke* s = Sc().Find(id)) {
            moved.push_back(*s);
            core::MoveStroke(moved.back(), d);
        }
    std::vector<core::Change> ch;
    if (!Sc().Modify(moved, &ch)) return false;
    Apply(ch);
    AfterHistoryChange();
    return true;
}

void App::OpenRadialForTest(POINT screen) {
    if (radial_) radial_->Open(screen, false);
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
        Sc().ExpireTemporal(&ch);
        for (Monitor& m : monitors_)
            if (m.canvas) {
                m.canvas->ClearTemporal();
                m.canvas->ResetTemporalOpacity();
            }
        ink_.Reset();
        fading_ = false;
        KeepGeometryOf(Sc().Strokes());
        size_t n = selected_.size();
        selected_.erase(std::remove_if(selected_.begin(), selected_.end(), [&](uint32_t id) { return !Sc().Find(id); }),
                        selected_.end());
        if (n != selected_.size()) RenderOverlay();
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

void App::PauseInk() {
    if (!temporal_) return;
    ink_.StrokeStarted();  // mientras se dibuja, el reloj no corre
    StopTimer(hwnd_, kTimerInk);
    if (fading_) {
        fading_ = false;
        for (Monitor& x : monitors_)
            if (x.canvas) x.canvas->ResetTemporalOpacity();
    }
}

void App::ResumeInk() {
    if (Sc().HasTemporal()) {
        ink_.StrokeEnded(NowSeconds());
        ScheduleInk();
    } else {
        ink_.Reset();
    }
}

// ---------------------------------------------------------------- entrada

void App::PointerDown(Canvas* c, Pt screenPt, float pressure) {
    if (!Drawing() || c->Surface() != drawSurface_ || drag_ != Drag::None) return;
    if (lz_.on) return;  // en el zoom en vivo no se dibuja: lo que se ve no está donde se pulsa
    if (mirrorPick_) {  // ventana espejo: este clic elige la ventana y no dibuja
        RECT r = c->Rect();
        HWND h = WindowAt({r.left + (LONG)screenPt.x, r.top + (LONG)screenPt.y});
        EndMirrorPick();
        if (h) OpenMirror(h);
        else Notify(Tx(S::MirrorNoWindow), 3000);
        if (bar_) bar_->Refresh();
        return;
    }
    if (ClockHit(c, screenPt)) {  // un clic en la cuenta atrás la para
        StopCountdown();
        return;
    }
    if (viewDirty_) RenderSpace();  // la vista que se ve es con la que se dibuja
    // Las herramientas trabajan en coordenadas de la escena (en el zoom, las de la imagen); el recorte, en pantalla.
    Pt p = cropArmed_ ? screenPt : ToScene(c, screenPt);
    if (bar_) bar_->CloseTransient();
    if (radial_ && radial_->Visible()) {  // un clic fuera del menú radial lo cierra
        radial_->Close();
        return;
    }
    dragCanvas_ = c;
    dragStart_ = dragLast_ = p;
    int surface = SceneSurface(c);
    float tol = SceneScale(c);
    if (cropArmed_) {
        drag_ = Drag::Crop;
        band_ = {p.x, p.y, p.x, p.y};
        return;
    }
    if (editing_) {
        if (textCanvas_ == c && Inside(core::Inflate(core::StrokeBounds(text_), 4), p)) return;  // sigue escribiendo
        FinishText();
    }
    switch (tool_) {
    case core::Tool::Select: {
        int h = selSurface_ == surface ? HandleAt(p) : -1;
        Box sb = SelectionBox();
        if (h < 0 && !(selSurface_ == surface && !sb.Empty() && Inside(core::Inflate(sb, 4), p))) {
            uint32_t id = Sc().HitTest(surface, p, 6 * tol);
            selected_.clear();
            selSurface_ = surface;
            if (id) selected_.push_back(id);
        }
        before_.clear();
        for (uint32_t id : selected_)
            if (const Stroke* s = Sc().Find(id)) before_.push_back(*s);
        selStartBox_ = SelectionBox();
        if (h >= 0) {
            drag_ = Drag::Resize;
            handle_ = h;
        } else if (!selected_.empty()) {
            drag_ = Drag::Move;
        } else {
            drag_ = Drag::Band;
            band_ = {p.x, p.y, p.x, p.y};
        }
        RenderOverlay();
        g_gfx.Commit();
        if (bar_) bar_->Refresh();
        return;
    }
    case core::Tool::Eraser:
        drag_ = Drag::Erase;
        erased_ = 0;
        EraseAt(c, p, p);
        return;
    case core::Tool::Text: {
        uint32_t id = Sc().HitTest(surface, p, 4 * tol, false);
        const Stroke* s = id ? Sc().Find(id) : nullptr;
        dragCanvas_ = nullptr;
        StartText(c, p, s && s->tool == core::Tool::Text ? id : 0);
        return;
    }
    case core::Tool::Laser:
        dragCanvas_ = nullptr;
        return;  // el láser solo sigue al cursor
    default:
        StartStroke(c, p, pressure);
    }
}

void App::StartStroke(Canvas* c, Pt p, float pressure) {
    ClearSelection();
    int mw = c->Width(), mh = c->Height();
    float k = SceneScale(c);
    float w = WidthPxFor(c->Surface()) * k;
    live_ = Stroke{};
    live_.surface = SceneSurface(c);
    live_.tool = tool_;
    live_.color = Color();
    live_.width = tool_ == core::Tool::Highlighter ? w * 3 : w;
    live_.border = tool_ == core::Tool::Highlighter || tool_ == core::Tool::Censor ? 0 : core::BorderPx(w / k, mw, mh) * k;
    live_.rounded = rounded_;
    live_.temporal = temporal_ && tool_ != core::Tool::Censor;
    live_.pts = {p};
    if (tool_ == core::Tool::Pen && pressure >= 0) live_.pressure = {pressure};
    if (tool_ == core::Tool::Number) live_.number = Sc().NextNumber(live_.surface);
    drag_ = Drag::Stroke;
    liveDrawn_ = {};
    liveRendered_ = 0;
    smartDone_ = false;
    smartAnchor_ = p;
    if (tool_ == core::Tool::Pen) StartTimer(hwnd_, kTimerSmart, (UINT)(core::kSmartHoldSeconds * 1000));
    if (live_.temporal) PauseInk();
    RenderLive();
}

void App::PointerMove(Canvas* c, const std::vector<Pt>& screenPts, const std::vector<float>* pressure) {
    if (screenPts.empty()) return;
    if (drag_ == Drag::None || c != dragCanvas_) {
        PointerHover(c, screenPts.back());
        return;
    }
    std::vector<Pt> pts = screenPts;
    if (drag_ != Drag::Crop)
        for (Pt& q : pts) q = ToScene(c, q);
    Pt p = pts.back();
    switch (drag_) {
    case Drag::Stroke: {
        if (smartDone_) break;  // ya convertido en forma: queda fijo hasta soltar
        bool shift = ShiftDown();
        Pt first = live_.pts.front();
        switch (live_.tool) {
        case core::Tool::Rect:
        case core::Tool::Ellipse:
        case core::Tool::Censor:
            live_.pts = {first, shift ? core::SnapSquare(first, p) : p};
            break;
        case core::Tool::Line:
            live_.pts = {first, shift ? core::SnapAngle(first, p) : p};
            break;
        case core::Tool::Number:
            if (core::Dist(first, p) > core::NumberRadius(live_.width)) live_.pts = {first, shift ? core::SnapAngle(first, p) : p};
            else live_.pts = {first};
            break;
        case core::Tool::Arrow:
            if (shift) {
                live_.pts = {first, core::SnapAngle(first, p)};
            } else {
                for (Pt q : pts)
                    if (core::AcceptPoint(live_.pts, q, 2.f)) live_.pts.push_back(q);
            }
            break;
        default:  // lápiz y subrayador
            if (shift) {
                StopTimer(hwnd_, kTimerSmart);  // con Mayús ya es una recta: sin forma inteligente
                live_.pts = {first, core::SnapAngle(first, p)};
                live_.pressure.clear();
            } else {
                bool withPressure = !live_.pressure.empty() && live_.pressure.size() == live_.pts.size();
                for (size_t i = 0; i < pts.size(); ++i)
                    if (core::AcceptPoint(live_.pts, pts[i], 1.f)) {
                        live_.pts.push_back(pts[i]);
                        if (withPressure)
                            live_.pressure.push_back(pressure && i < pressure->size() ? (*pressure)[i] : live_.pressure.back());
                    }
                if (!withPressure) live_.pressure.clear();
                // Forma inteligente: el reloj vuelve a empezar cada vez que el cursor se mueve.
                if (live_.tool == core::Tool::Pen && core::Dist(p, smartAnchor_) > core::kSmartStillPx) {
                    smartAnchor_ = p;
                    StartTimer(hwnd_, kTimerSmart, (UINT)(core::kSmartHoldSeconds * 1000));
                }
            }
            break;
        }
        if (!renderPending_) {
            renderPending_ = true;
            PostMessageW(hwnd_, WM_APP_RENDER, 0, 0);
        }
        break;
    }
    case Drag::Move:
    case Drag::Resize: {
        std::vector<Stroke> moved = before_;
        if (drag_ == Drag::Move) {
            for (Stroke& s : moved) core::MoveStroke(s, p - dragStart_);
        } else {
            Box b = selStartBox_;
            if (handle_ == 0 || handle_ == 2) b.l = p.x;
            else b.r = p.x;
            if (handle_ == 0 || handle_ == 1) b.t = p.y;
            else b.b = p.y;
            if (b.r - b.l < 8 && b.r - b.l > -8) break;
            if (b.b - b.t < 8 && b.b - b.t > -8) break;
            for (Stroke& s : moved) core::ScaleStroke(s, selStartBox_, b);
        }
        std::vector<core::Change> ch;
        Sc().Preview(moved, &ch);
        Apply(ch);
        RenderOverlay();
        g_gfx.Commit();
        break;
    }
    case Drag::Band:
        band_ = core::Normalized(dragStart_, p);
        RenderOverlay();
        g_gfx.Commit();
        break;
    case Drag::Crop: {
        band_ = core::Normalized(dragStart_, p);
        RECT r = c->Rect();
        if (cropFrame_)
            cropFrame_->SetRect({r.left + (LONG)band_.l, r.top + (LONG)band_.t, r.left + (LONG)band_.r, r.top + (LONG)band_.b});
        break;
    }
    case Drag::Erase:
        for (Pt q : pts) {
            EraseAt(c, dragLast_, q);
            dragLast_ = q;
        }
        break;
    default:
        break;
    }
    dragLast_ = p;
}

void App::PointerUp(Canvas* c) {
    if (drag_ == Drag::None || c != dragCanvas_) return;
    Drag d = drag_;
    drag_ = Drag::None;
    dragCanvas_ = nullptr;
    switch (d) {
    case Drag::Stroke:
        FinishStroke(c);
        break;
    case Drag::Move:
    case Drag::Resize:
        if (core::Dist(dragStart_, dragLast_) >= 1) Sc().RecordModify(before_);
        before_.clear();
        AfterHistoryChange();
        break;
    case Drag::Band: {
        if (core::Dist(dragStart_, dragLast_) > kClickSlop * SceneScale(c)) selected_ = Sc().InBox(SceneSurface(c), band_);
        band_ = {};
        RenderOverlay();
        g_gfx.Commit();
        if (bar_) bar_->Refresh();
        break;
    }
    case Drag::Erase:
        if (erased_ > 1) Sc().MergeLast(erased_);  // un arrastre del borrador se deshace de una vez
        erased_ = 0;
        AfterHistoryChange();
        break;
    case Drag::Crop: {
        cropArmed_ = false;
        if (cropFrame_) cropFrame_->Hide();
        Box b = band_;
        band_ = {};
        UpdateCursor();
        RECT r = c->Rect();
        RECT crop = {r.left + (LONG)b.l, r.top + (LONG)b.t, r.left + (LONG)std::ceil(b.r), r.top + (LONG)std::ceil(b.b)};
        if (crop.right - crop.left >= 4 && crop.bottom - crop.top >= 4)
            CaptureToClipboard(MonitorFromWindow(c->Hwnd(), MONITOR_DEFAULTTONEAREST), crop);
        break;
    }
    default:
        break;
    }
    if (leaveAfterStroke_) {
        leaveAfterStroke_ = false;
        LeaveDraw();
    }
}

void App::FinishStroke(Canvas* c) {
    StopTimer(hwnd_, kTimerSmart);
    renderPending_ = false;
    c->ClearLive();
    liveDrawn_ = {};
    bool valid = !live_.pts.empty();
    auto spread = [&](float min) {
        return live_.pts.size() >= 2 && (std::fabs(live_.pts.front().x - live_.pts.back().x) >= min ||
                                         std::fabs(live_.pts.front().y - live_.pts.back().y) >= min);
    };
    switch (live_.tool) {
    case core::Tool::Arrow: valid = core::Dist(live_.pts.front(), live_.pts.back()) >= 4; break;
    case core::Tool::Line: valid = spread(3); break;
    case core::Tool::Rect:
    case core::Tool::Ellipse:
    case core::Tool::Censor: valid = spread(3); break;
    default: break;
    }
    std::vector<core::Change> ch;
    if (valid) {
        if (smartDone_) {
            // Primero el trazo original y luego la forma: Ctrl+Z recupera lo dibujado a mano.
            Stroke orig = live_;
            orig.tool = core::Tool::Pen;
            orig.pts = smartOrig_;
            orig.pressure = smartOrigPressure_;
            uint32_t id = Sc().Add(orig, nullptr);
            Sc().Replace(id, live_, &ch);
        } else {
            Sc().Add(live_, &ch);
        }
        Apply(ch);  // en el mismo Commit que borra la capa del trazo en curso: sin parpadeo
    }
    if (live_.temporal) ResumeInk();
    live_.pts.clear();
    smartDone_ = false;
    AfterHistoryChange();
}

void App::RenderLive() {
    renderPending_ = false;
    if (drag_ != Drag::Stroke || !dragCanvas_) return;
    Box dirty;
    bool incremental = (live_.tool == core::Tool::Pen || live_.tool == core::Tool::Highlighter) && live_.pts.size() > 2 &&
                       liveRendered_ >= 2 && liveRendered_ <= live_.pts.size();
    if (incremental) {
        // Solo cambia el final: los últimos puntos (el suavizado depende de los vecinos).
        size_t from = liveRendered_ > 3 ? liveRendered_ - 3 : 0;
        std::vector<Pt> tail(live_.pts.begin() + from, live_.pts.end());
        dirty = core::Inflate(core::Bounds(tail), core::MaxHalfWidth(live_) + live_.border + 2);
        // En casillas de 64 px: la zona pintada del trazo en curso queda como unas pocas casillas y no como cientos
        // de rectángulos sueltos, que hacían cada Commit más lento cuanto más largo era el trazo.
        constexpr float kTile = 64;
        dirty = {std::floor(dirty.l / kTile) * kTile, std::floor(dirty.t / kTile) * kTile, std::ceil(dirty.r / kTile) * kTile,
                 std::ceil(dirty.b / kTile) * kTile};
    } else {
        dirty = core::Union(liveDrawn_, core::StrokeBounds(live_));
    }
    liveRendered_ = live_.pts.size();
    liveDrawn_ = core::Union(liveDrawn_, dirty);
    const Stroke& s = live_;
    LARGE_INTEGER t0, t1, f;
    QueryPerformanceCounter(&t0);
    dragCanvas_->DrawLive(dirty, [&](ID2D1DeviceContext* dc) { DrawStroke(dc, s, incremental ? &dirty : nullptr); });
    g_gfx.Commit();
    if (g_counters.liveMs) {  // prueba de estrés: el trabajo, sin la espera al fotograma
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&f);
        g_counters.liveMs->push_back((t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart);
    }
    g_gfx.WaitFrame();  // como mucho un pintado por fotograma
}

void App::OnSmartTimer() {
    StopTimer(hwnd_, kTimerSmart);
    if (drag_ != Drag::Stroke || live_.tool != core::Tool::Pen || smartDone_ || ShiftDown()) return;
    core::Shape sh;
    if (!core::RecognizeShape(live_.pts, &sh)) return;
    smartOrig_ = live_.pts;
    smartOrigPressure_ = live_.pressure;
    live_.pressure.clear();
    live_.tool = sh.tool;
    live_.pts = {sh.a, sh.b};
    smartDone_ = true;
    liveRendered_ = 0;
    RenderLive();
}

// ---------------------------------------------------------------- selección

Box App::SelectionBox() const {
    Box b;
    for (uint32_t id : selected_)
        if (const Stroke* s = Sc().Find(id)) b = core::Union(b, core::StrokeBounds(*s));
    return b;
}

int App::HandleAt(Pt p) const {
    if (selected_.empty()) return -1;
    Box b = SelectionBox();
    Pt corners[4] = {{b.l, b.t}, {b.r, b.t}, {b.l, b.b}, {b.r, b.b}};
    for (int i = 0; i < 4; ++i)
        if (core::Dist(p, corners[i]) <= 10) return i;
    return -1;
}

void App::ClearSelection() {
    if (selected_.empty() && band_.Empty()) return;
    selected_.clear();
    band_ = {};
    RenderOverlay();
    g_gfx.Commit();
}

void App::DeleteSelection() {
    std::vector<core::Change> ch;
    if (Sc().RemoveIds(selected_, &ch)) Apply(ch);
    selected_.clear();
    RenderOverlay();
    AfterHistoryChange();
}

void App::DuplicateSelection() {
    std::vector<Stroke> copies;
    for (uint32_t id : selected_)
        if (const Stroke* s = Sc().Find(id)) {
            copies.push_back(*s);
            core::MoveStroke(copies.back(), {24, 24});
            if (copies.back().tool == core::Tool::Number) copies.back().number = Sc().NextNumber(s->surface) + (int)copies.size() - 1;
        }
    if (copies.empty()) return;
    std::vector<core::Change> ch;
    selected_ = Sc().AddMany(std::move(copies), &ch);
    Apply(ch);
    AfterHistoryChange();
}

void App::RecolorSelection() {
    std::vector<Stroke> changed;
    for (uint32_t id : selected_)
        if (const Stroke* s = Sc().Find(id))
            if (s->tool != core::Tool::Censor && s->color != Color()) {
                changed.push_back(*s);
                changed.back().color = Color();
            }
    std::vector<core::Change> ch;
    if (Sc().Modify(changed, &ch)) Apply(ch);
    AfterHistoryChange();
}

void App::RenderOverlay() {
    static Box drawn;
    static Canvas* drawnOn = nullptr;
    Canvas* c = editing_ ? textCanvas_ : selSurface_ >= 0 ? SceneCanvas(selSurface_) : nullptr;
    if (drag_ == Drag::Stroke) return;  // la capa la usa el trazo en curso
    if (drawnOn && (drawnOn != c || !CanvasCount())) {
        bool alive = false;
        for (Monitor& m : monitors_) alive |= m.canvas.get() == drawnOn;
        if (alive) drawnOn->ClearLive();
        drawn = {};
        drawnOn = nullptr;
    }
    if (!c) return;
    Box nb;
    Box sel = SelectionBox();
    D2D1_RECT_F caret{};
    if (editing_) {
        text_.text = edit_.Text();
        MeasureText(text_);
        caret = CaretRect(text_, edit_.Caret());
        nb = core::Union(core::Inflate(core::StrokeBounds(text_), 6), {caret.left - 2, caret.top - 2, caret.right + 2, caret.bottom + 2});
    } else {
        if (!sel.Empty()) nb = core::Inflate(sel, 10);
        if (!band_.Empty()) nb = core::Union(nb, core::Inflate(band_, 4));
    }
    if (nb.Empty()) {
        if (!drawn.Empty()) c->ClearLive();
        drawn = {};
        drawnOn = c;
        return;
    }
    Box dirty = core::Union(drawn, nb);
    bool editing = editing_;
    Box band = band_;
    bool handles = tool_ == core::Tool::Select;
    c->DrawLive(dirty, [&](ID2D1DeviceContext* dc) {
        if (editing) {
            Stroke t = text_;
            t.id = 0;
            DrawStroke(dc, t);
            Com<ID2D1SolidColorBrush> b;
            dc->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), b.put());
            if (b) {
                uint32_t col = t.background ? t.color : ContrastColor(t.color) | 0xFF000000;
                b->SetColor(D2D1::ColorF(((col >> 16) & 255) / 255.f, ((col >> 8) & 255) / 255.f, (col & 255) / 255.f));
                D2D1_RECT_F outer = {caret.left - 1, caret.top - 1, caret.right + 1, caret.bottom + 1};
                dc->FillRectangle(outer, b.get());
                b->SetColor(D2D1::ColorF(((t.color >> 16) & 255) / 255.f, ((t.color >> 8) & 255) / 255.f, (t.color & 255) / 255.f));
                dc->FillRectangle(caret, b.get());
            }
            return;
        }
        if (!sel.Empty()) DrawSelectionFrame(dc, sel, handles);
        if (!band.Empty()) DrawSelectionFrame(dc, band, false);
    });
    drawn = nb;
    drawnOn = c;
}

// ---------------------------------------------------------------- borrador

void App::EraseAt(Canvas* c, Pt a, Pt b) {
    float r = std::max(8.f, WidthPxFor(c->Surface()) * 1.5f) * SceneScale(c);
    int n = std::max(1, (int)(core::Dist(a, b) / 4));
    std::vector<core::Change> ch;
    for (int i = 0; i <= n; ++i) {
        Pt q = a + (b - a) * ((float)i / n);
        // La censura no se borra al pasar: solo seleccionándola y suprimiéndola, o con «Borrar todo» confirmado.
        uint32_t id = Sc().HitTest(SceneSurface(c), q, r, false);
        if (id && Sc().RemoveIds({id}, &ch)) ++erased_;
    }
    if (ch.empty()) return;
    Apply(ch);
    g_gfx.Commit();
}

// ---------------------------------------------------------------- texto

void App::StartText(Canvas* c, Pt p, uint32_t existing) {
    ClearSelection();
    int surface = SceneSurface(c);
    float k = SceneScale(c);
    textMerge_ = 0;
    if (existing) {
        // Editar un texto: sale del documento mientras se escribe y vuelve al terminar, en una sola acción.
        text_ = *Sc().Find(existing);
        edit_.Set(text_.text);
        std::vector<core::Change> ch;
        Sc().RemoveIds({existing}, &ch);
        Apply(ch);
        textMerge_ = 1;
    } else {
        text_ = Stroke{};
        text_.tool = core::Tool::Text;
        text_.surface = surface;
        text_.color = Color();
        text_.fontSize = FontPxFor(c->Surface()) * k;
        text_.border = core::BorderPx(WidthPxFor(c->Surface()), c->Width(), c->Height()) * k;
        text_.mono = textMono_;
        text_.background = textBackground_;
        text_.temporal = temporal_;
        text_.pts = {{p.x, p.y - text_.fontSize * 0.65f}};
        edit_.Set(L"");
    }
    text_.id = 0;
    editing_ = true;
    textCanvas_ = c;
    if (text_.temporal) PauseInk();
    RenderOverlay();
    g_gfx.Commit();
    UpdateCursor();
}

void App::FinishText() {
    if (!editing_) return;
    editing_ = false;
    std::wstring t = edit_.Text();
    while (!t.empty() && (t.back() == L' ' || t.back() == L'\n')) t.pop_back();
    RenderOverlay();  // borra el texto en edición de la capa del trazo en curso
    textCanvas_ = nullptr;
    std::vector<core::Change> ch;
    bool added = false;
    if (t.find_first_not_of(L" \n") != std::wstring::npos) {
        text_.text = t;
        MeasureText(text_);
        Sc().Add(text_, &ch);
        added = true;
    }
    if (textMerge_ && added) Sc().MergeLast(2);
    textMerge_ = 0;
    Apply(ch);
    if (text_.temporal) ResumeInk();
    AfterHistoryChange();
    UpdateCursor();
}

bool App::Char(wchar_t ch) {
    if (!editing_) return false;
    if (ch == 8 || ch == 127 || ch == 27) return true;  // los gestiona Key
    if (ch == 10) {                                       // Ctrl+Intro: terminar
        FinishText();
        return true;
    }
    if (ch < 32 && ch != 13 && ch != 9) return true;
    edit_.Insert(ch);
    RenderOverlay();
    g_gfx.Commit();
    return true;
}

// ---------------------------------------------------------------- láser

void App::PointerHover(Canvas* c, Pt p) {
    if (!Drawing() || c->Surface() != drawSurface_) return;
    if (lz_.on) {
        LiveFollow(c, p);
        return;
    }
    if (Zooming() && c->Surface() == spaceSurface_) FollowZoom(c, p);
    if (mirrorPick_ && cropFrame_) {  // marco privado alrededor de la ventana que se elegiría
        RECT r = c->Rect(), f{};
        if (HWND h = WindowAt({r.left + (LONG)p.x, r.top + (LONG)p.y});
            h && SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &f, sizeof f)))
            cropFrame_->SetRect(f);
        else
            cropFrame_->Hide();
    }
    if (tool_ == core::Tool::Select) SetCursor(Cursor());
    if (tool_ != core::Tool::Laser) return;
    AddLaserPoint(c, p);
}

void App::AddLaserPoint(Canvas* c, Pt p) {
    if (laserCanvas_ && laserCanvas_ != c) ClearLaserTrail();
    laserCanvas_ = c;
    laser_.push_back({p, NowSeconds()});
    if (!laserPending_) {
        laserPending_ = true;
        PostMessageW(hwnd_, WM_APP_LASER, 0, 0);
    }
}

// Láser en modo ratón: el lienzo deja pasar los clics y la estela sigue al cursor por la entrada en bruto.
void App::SetPointer(bool on) {
    if (on == pointerOn_) return;
    pointerOn_ = on;
    pointerAt_ = {LONG_MIN, LONG_MIN};
    UpdateRawInput();
    if (on) {
        FollowPointer();
    } else {
        ClearLaserTrail();
        ReleaseIdleCanvases();
        g_gfx.Commit();
    }
    Log(on ? "Láser en modo ratón" : "Láser en modo ratón apagado");
    if (bar_) bar_->Refresh();
}

void App::FollowPointer() {
    if (!pointerOn_) return;
    POINT p;
    GetCursorPos(&p);
    if (p.x == pointerAt_.x && p.y == pointerAt_.y) return;  // varios mensajes por píxel: uno basta
    pointerAt_ = p;
    Monitor* m = MonitorAt(p);
    if (!m) return;
    // Donde se dibuja con la herramienta láser, ya lo pinta el lienzo con su propio movimiento.
    if (Drawing() && m->surface == drawSurface_ && tool_ == core::Tool::Laser) return;
    Canvas* c = EnsureCanvas(*m);
    if (c) AddLaserPoint(c, c->ToLocal(p));
}

void App::PointerLeave(Canvas* c) {
    if (c == laserCanvas_) {
        ClearLaserTrail();
        g_gfx.Commit();
    }
}

void App::RenderLaser() {
    laserPending_ = false;
    if (!laserCanvas_ || laser_.empty()) return;
    double now = NowSeconds();
    if (now - laserAt_ < kFrameSeconds) {  // ya hay un fotograma reciente: el siguiente lo pinta el temporizador
        StartTimer(hwnd_, kTimerLaser, (UINT)std::ceil((kFrameSeconds - (now - laserAt_)) * 1000));
        return;
    }
    laserAt_ = now;
    StopTimer(hwnd_, kTimerLaser);
    // Se apagan los puntos viejos; la punta se queda mientras el cursor esté encima.
    size_t drop = 0;
    while (drop + 1 < laser_.size() && now - laser_[drop].t > kLaserLife) ++drop;
    if (laser_.size() - drop > 400) drop = laser_.size() - 400;
    laser_.erase(laser_.begin(), laser_.begin() + drop);
    float w = std::max(5.f, WidthPxFor(laserCanvas_->Surface()) * 1.3f);
    Box nb = LaserBounds(laser_, w);
    Box dirty = core::Union(laserDrawn_, nb);
    uint32_t color = Color();
    const std::vector<LaserPoint>& trail = laser_;
    laserCanvas_->DrawLaser(dirty, [&](ID2D1DeviceContext* dc) { DrawLaser(dc, trail, now, color, w); });
    laserDrawn_ = nb;
    g_gfx.Commit();
    // Queda estela por apagar: otro fotograma. Con la punta sola y quieta, nada.
    if (laser_.size() > 1) StartTimer(hwnd_, kTimerLaser, (UINT)(kFrameSeconds * 1000) + 1);
}

void App::ClearLaserTrail() {
    StopTimer(hwnd_, kTimerLaser);
    laser_.clear();
    laserDrawn_ = {};
    if (laserCanvas_) {
        for (Monitor& m : monitors_)
            if (m.canvas.get() == laserCanvas_) laserCanvas_->ClearLaser();
    }
    laserCanvas_ = nullptr;
}

// ---------------------------------------------------------------- foco

float App::FocusDiameterPx(int surface) const {
    for (const Monitor& m : monitors_)
        if (m.surface == surface)
            return focusSizeRef_ / core::ScaleTo720(m.rect.right - m.rect.left, m.rect.bottom - m.rect.top);
    return focusSizeRef_ * 1.5f;
}

void App::SetRawInput(bool on) {
    if (on == rawInput_) return;
    // Solo el ratón, y solo mientras el foco o el láser en modo ratón están puestos: nunca el teclado.
    RAWINPUTDEVICE rid{0x01, 0x02, (DWORD)(on ? RIDEV_INPUTSINK : RIDEV_REMOVE), on ? hwnd_ : nullptr};
    if (RegisterRawInputDevices(&rid, 1, sizeof rid)) rawInput_ = on;
    else Log("RegisterRawInputDevices falló: %lu", GetLastError());
}

// ---------------------------------------------------------------- resaltar clics y cursor

void App::SetClickRings(bool on) {
    clicksOn_ = on;
    UpdateRawInput();
    if (!on) {
        ringSurface_ = -1;
        ReleaseIdleCanvases();
        g_gfx.Commit();
    }
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::SetHalo(bool on) {
    haloOn_ = on;
    UpdateRawInput();
    FollowHalo();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::OnRawInput(HRAWINPUT h) {
    RAWINPUT ri;
    UINT size = sizeof ri;
    if (GetRawInputData(h, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1) return;
    if (ri.header.dwType == RIM_TYPEKEYBOARD) {
        if (keysOn_) OnRawKey(ri.data.keyboard);
        return;
    }
    if (ri.header.dwType != RIM_TYPEMOUSE) return;
    USHORT b = ri.data.mouse.usButtonFlags;
    if (clicksOn_ && (b & (RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN)))
        ClickRing((b & RI_MOUSE_RIGHT_BUTTON_DOWN) != 0);
    if (haloOn_ && !haloPending_) {  // un movimiento por mensaje: se agrupan como los del foco
        haloPending_ = true;
        PostMessageW(hwnd_, WM_APP_HALO, 0, 0);
    }
}

// ---------------------------------------------------------------- mostrar atajos

void App::SetShowKeys(bool on) {
    keysOn_ = on;
    SetRawKeyboard(on);
    keysHeldVk_ = 0;
    if (!on) {
        if (Canvas* c = CanvasFor(keysSurface_)) c->ClearKeys();
        keysSurface_ = -1;
        keysDrawn_ = {};
        ReleaseIdleCanvases();
        g_gfx.Commit();
    }
    SaveSettings();
    if (bar_) bar_->Refresh();
}

namespace {
enum : unsigned { kLCtrl = 1, kRCtrl = 2, kLAlt = 4, kRAlt = 8, kLShift = 16, kRShift = 32, kLWin = 64, kRWin = 128 };
}

void App::SetRawKeyboard(bool on) {
    if (on == rawKeyboard_) return;
    // El teclado solo mientras «Mostrar atajos» está puesto. Sin RIDEV_NOLEGACY: las ventanas reciben sus teclas.
    RAWINPUTDEVICE rid{0x01, 0x06, (DWORD)(on ? RIDEV_INPUTSINK : RIDEV_REMOVE), on ? hwnd_ : nullptr};
    if (!RegisterRawInputDevices(&rid, 1, sizeof rid)) {
        Log("RegisterRawInputDevices(teclado) falló: %lu", GetLastError());
        return;
    }
    rawKeyboard_ = on;
    keysHeldVk_ = 0;
    keyMods_ = 0;
    if (on) {  // lo que ya esté pulsado al empezar
        const struct {
            int vk;
            unsigned bit;
        } mods[] = {{VK_LCONTROL, kLCtrl}, {VK_RCONTROL, kRCtrl}, {VK_LMENU, kLAlt},  {VK_RMENU, kRAlt},
                    {VK_LSHIFT, kLShift},  {VK_RSHIFT, kRShift},  {VK_LWIN, kLWin},   {VK_RWIN, kRWin}};
        for (const auto& m : mods)
            if (GetAsyncKeyState(m.vk) & 0x8000) keyMods_ |= m.bit;
    }
}

void App::OnRawKey(const RAWKEYBOARD& k) {
    // Cada pulsación se decide aquí y se olvida: nada se guarda, se cuenta ni va al registro. Los modificadores se
    // siguen con la propia entrada: al procesar este mensaje, el estado actual del teclado puede ir ya por delante.
    bool up = (k.Flags & RI_KEY_BREAK) != 0, e0 = (k.Flags & RI_KEY_E0) != 0;
    unsigned bit = 0;
    switch (k.VKey) {
    case VK_CONTROL: bit = e0 ? kRCtrl : kLCtrl; break;
    case VK_LCONTROL: bit = kLCtrl; break;
    case VK_RCONTROL: bit = kRCtrl; break;
    case VK_MENU: bit = e0 ? kRAlt : kLAlt; break;
    case VK_LMENU: bit = kLAlt; break;
    case VK_RMENU: bit = kRAlt; break;
    case VK_SHIFT: bit = k.MakeCode == 0x36 ? kRShift : kLShift; break;
    case VK_LSHIFT: bit = kLShift; break;
    case VK_RSHIFT: bit = kRShift; break;
    case VK_LWIN: bit = kLWin; break;
    case VK_RWIN: bit = kRWin; break;
    }
    if (bit) {
        keyMods_ = up ? keyMods_ & ~bit : keyMods_ | bit;
        return;
    }
    if (up) {
        if (k.VKey == keysHeldVk_) keysHeldVk_ = 0;
        return;
    }
    if (k.VKey == keysHeldVk_) return;  // repetición de la tecla mantenida
    core::KeyPress p;
    p.vk = k.VKey;
    p.ctrl = keyMods_ & (kLCtrl | kRCtrl);
    p.alt = keyMods_ & (kLAlt | kRAlt);
    p.shift = keyMods_ & (kLShift | kRShift);
    p.win = keyMods_ & (kLWin | kRWin);
    p.altGr = keyMods_ & kRAlt;
    if (!p.ctrl && !p.alt && !p.win) return;  // lo normal: texto que no se mira
    p.ch = (wchar_t)(MapVirtualKeyW(k.VKey, MAPVK_VK_TO_CHAR) & 0xFFFF);
    std::wstring text = core::ShortcutText(p, lang_ == "es");
    if (text.empty()) return;
    keysHeldVk_ = k.VKey;
    ShowShortcut(text);
}

void App::ShowShortcut(const std::wstring& text) {
    // Dónde: dentro de la ventana reflejada si hay espejo (es lo que se comparte); si no, abajo en el centro del
    // monitor de la ventana activa.
    RECT area{};
    HMONITOR hm = nullptr;
    if (mirror_ && IsWindow(mirror_->Source()) && !IsIconic(mirror_->Source())) {
        if (FAILED(DwmGetWindowAttribute(mirror_->Source(), DWMWA_EXTENDED_FRAME_BOUNDS, &area, sizeof area)))
            GetWindowRect(mirror_->Source(), &area);
        hm = MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST);
    } else {
        HWND fg = GetForegroundWindow();
        POINT p;
        GetCursorPos(&p);
        hm = fg ? MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        GetMonitorInfoW(hm, &mi);
        area = mi.rcWork;
    }
    Monitor* m = nullptr;
    for (Monitor& x : monitors_)
        if (x.handle == hm) m = &x;
    Canvas* c = m ? EnsureCanvas(*m) : nullptr;
    if (!c) return;
    if (keysSurface_ != m->surface) {
        if (Canvas* old = CanvasFor(keysSurface_)) old->ClearKeys();
        keysDrawn_ = {};
        keysSurface_ = m->surface;
        ReleaseIdleCanvases();
    }
    // Tamaño a 720p: letra de 22 px, como un subtítulo.
    float k = c->Height() / 720.f, size = std::round(22 * k), padX = std::round(16 * k), padY = std::round(8 * k);
    float tw = size * text.size() * 0.6f;
    Com<IDWriteTextLayout> lay;
    if (SUCCEEDED(g_gfx.dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), ui::Font(size, true), 4000, size * 3, lay.put()))) {
        DWRITE_TEXT_METRICS tm;
        if (SUCCEEDED(lay->GetMetrics(&tm))) tw = tm.widthIncludingTrailingWhitespace;
    }
    float w = std::ceil(tw + 2 * padX), h = std::ceil(size * 1.35f + 2 * padY);
    RECT r = c->Rect();
    float cx = (area.left + area.right) / 2.f - r.left, bottom = area.bottom - r.top - std::round(36 * k);
    Box box = {std::round(cx - w / 2), std::round(bottom - h), std::round(cx - w / 2) + w, std::round(bottom)};
    Box dirty = keysDrawn_.r > keysDrawn_.l ? core::Union(keysDrawn_, core::Inflate(box, 2)) : core::Inflate(box, 2);
    bool reduce = ReduceAnimations();
    c->DrawKeys(
        dirty,
        [&](ID2D1DeviceContext* dc) {
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(box.l + 0.5f, box.t + 0.5f, box.r - 0.5f, box.b - 0.5f),
                                                     10 * k, 10 * k);
            dc->FillRoundedRectangle(rr, ui::Brush(dc, 0xEB16171A));
            dc->DrawRoundedRectangle(rr, ui::Brush(dc, 0xFF6C7BF0), std::max(1.5f, 2 * k));
            ui::Text(dc, text.c_str(), D2D1::RectF(box.l, box.t, box.r, box.b), size, 0xFFFFFFFF, true, true);
        },
        reduce ? 1.5 : 1.2, reduce ? 0 : 0.3);
    keysDrawn_ = core::Inflate(box, 2);
    g_gfx.Commit();
}

void App::ClickRing(bool right) {
    // Solo en modo ratón: en modo dibujo los clics dibujan. Tampoco en lo que no ven los demás (barra, ajustes...).
    if (!clicksOn_ || Drawing()) return;
    POINT p;
    GetCursorPos(&p);
    DWORD affinity = WDA_NONE;
    if (HWND w = WindowFromPoint(p); w && GetWindowDisplayAffinity(GetAncestor(w, GA_ROOT), &affinity) && affinity != WDA_NONE)
        return;
    Monitor* m = MonitorAt(p);
    Canvas* c = m ? EnsureCanvas(*m) : nullptr;
    if (!c) return;
    int old = ringSurface_;
    ringSurface_ = m->surface;
    c->Ring(c->ToLocal(p), right);
    if (old != ringSurface_) ReleaseIdleCanvases();
    g_gfx.Commit();
}

void App::FollowHalo() {
    haloPending_ = false;
    POINT p;
    GetCursorPos(&p);
    Monitor* m = haloOn_ && !Drawing() ? MonitorAt(p) : nullptr;
    int surface = m ? m->surface : -1;
    if (haloSurface_ != surface) {
        if (Canvas* old = CanvasFor(haloSurface_)) old->HideHalo();
        haloSurface_ = surface;
        ReleaseIdleCanvases();
    }
    if (Canvas* c = m ? EnsureCanvas(*m) : nullptr) c->ShowHalo(c->ToLocal(p));
    else haloSurface_ = -1;
    g_gfx.Commit();
}

void App::SetFocus(bool on) {
    if (on == focusOn_) return;
    focusOn_ = on;
    UpdateRawInput();
    if (on) {
        focusSurface_ = -1;
        FollowFocus();
    } else {
        StopTimer(hwnd_, kTimerFocus);
        if (Canvas* c = CanvasFor(focusSurface_)) c->HideFocus();
        focusSurface_ = -1;
        ReleaseIdleCanvases();
        g_gfx.Commit();
    }
    if (bar_) bar_->Refresh();
}

void App::SetFocusRect(bool rect) {
    focusRect_ = rect;
    UpdateFocusShape();
    SaveSettings();
    if (bar_) bar_->Refresh();
}

void App::UpdateFocusShape() {
    if (!focusOn_) return;
    focusSurface_ = -1;  // se rehace con el tamaño o la forma nuevos
    FollowFocus();
}

void App::FollowFocus() {
    focusPending_ = false;
    if (!focusOn_) return;
    double now = NowSeconds();
    if (now - focusAt_ < kFrameSeconds) {  // el ratón manda más movimientos que fotogramas
        StartTimer(hwnd_, kTimerFocus, (UINT)std::ceil((kFrameSeconds - (now - focusAt_)) * 1000));
        return;
    }
    focusAt_ = now;
    POINT p;
    GetCursorPos(&p);
    Monitor* m = MonitorAt(p);
    if (!m) return;
    if (m->surface != focusSurface_) {
        if (Canvas* old = CanvasFor(focusSurface_)) old->HideFocus();
        focusSurface_ = m->surface;
        Canvas* c = EnsureCanvas(*m);
        if (!c) return;
        float d = FocusDiameterPx(m->surface);
        c->ShowFocus(focusRect_, focusRect_ ? d * 1.6f : d, d);
        ReleaseIdleCanvases();
    }
    Canvas* c = CanvasFor(focusSurface_);
    if (!c) return;
    c->MoveFocus(c->ToLocal(p));
    g_gfx.Commit();
}

// ---------------------------------------------------------------- menú radial

void App::RightDown(Canvas* c, POINT screen) {
    if (!Drawing() || c->Surface() != drawSurface_ || drag_ != Drag::None || !radial_ || lz_.on) return;
    if (editing_) FinishText();
    if (bar_) bar_->CloseTransient();
    radialGesture_ = true;
    radialOrigin_ = screen;
    radial_->Open(screen, true);
}

void App::RightMove(POINT screen) {
    if (radialGesture_ && radial_) radial_->HoverAt(screen);
}

void App::RightUp(POINT screen) {
    if (!radialGesture_ || !radial_) return;
    radialGesture_ = false;
    radial_->ReleaseAt(screen);
}

void App::RightCancel() { radialGesture_ = false; }

// ---------------------------------------------------------------- copiar

void App::CopyScreen(bool crop) {
    if (crop) {
        if (!Drawing()) ToggleDraw();
        if (!Drawing()) return;
        if (editing_) FinishText();
        ClearSelection();
        cropArmed_ = true;
        UpdateCursor();
        Notify(Tx(S::CropHint), 3000);
        return;
    }
    HMONITOR mon;
    if (Monitor* m = Drawing() ? MonitorFor(drawSurface_) : nullptr) {
        mon = m->handle;
    } else {
        POINT p;
        GetCursorPos(&p);
        mon = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    CaptureToClipboard(mon, mi.rcMonitor);
}

bool EncodePng(const uint32_t* px, int w, int h, std::vector<uint8_t>* out) {
    Com<IWICImagingFactory> wic;
    Com<IStream> stream;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory),
                                (void**)wic.put())) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put())))
        return false;
    Com<IWICBitmapEncoder> enc;
    Com<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    UINT stride = (UINT)w * 4;
    if (FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, enc.put())) ||
        FAILED(enc->Initialize(stream.get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(frame.put(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(w, h)) || FAILED(frame->SetPixelFormat(&fmt)) ||
        !IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) ||
        FAILED(frame->WritePixels(h, stride, stride * h, (BYTE*)px)) || FAILED(frame->Commit()) || FAILED(enc->Commit()))
        return false;
    HGLOBAL hg = nullptr;
    if (FAILED(GetHGlobalFromStream(stream.get(), &hg)) || !hg) return false;
    STATSTG st{};
    if (FAILED(stream->Stat(&st, STATFLAG_NONAME))) return false;
    out->resize((size_t)st.cbSize.QuadPart);
    memcpy(out->data(), GlobalLock(hg), out->size());
    GlobalUnlock(hg);
    return true;
}

namespace {

// CF_DIB de 24 bits (de abajo arriba) a partir de píxeles BGRA de arriba abajo. Sin alfa: una captura no lo
// necesita y ocupa una cuarta parte menos mientras esté en el portapapeles (que la guarda en esta app).
HGLOBAL MakeDib(const uint32_t* px, int w, int h) {
    size_t stride = ((size_t)w * 3 + 3) & ~(size_t)3;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPINFOHEADER) + stride * h);
    if (!g) return nullptr;
    auto* dst = (BYTE*)GlobalLock(g);
    BITMAPINFOHEADER hdr{};
    hdr.biSize = sizeof hdr;
    hdr.biWidth = w;
    hdr.biHeight = h;
    hdr.biPlanes = 1;
    hdr.biBitCount = 24;
    hdr.biCompression = BI_RGB;
    hdr.biSizeImage = (DWORD)(stride * h);
    memcpy(dst, &hdr, sizeof hdr);
    for (int y = 0; y < h; ++y) {
        BYTE* row = dst + sizeof hdr + stride * (h - 1 - y);
        const uint32_t* src = px + (size_t)y * w;
        for (int x = 0; x < w; ++x) {
            row[x * 3] = (BYTE)src[x];
            row[x * 3 + 1] = (BYTE)(src[x] >> 8);
            row[x * 3 + 2] = (BYTE)(src[x] >> 16);
        }
    }
    GlobalUnlock(g);
    return g;
}

HGLOBAL CopyToGlobal(const std::vector<uint8_t>& data) {
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!g) return nullptr;
    memcpy(GlobalLock(g), data.data(), data.size());
    GlobalUnlock(g);
    return g;
}

}  // namespace

bool App::CaptureToClipboard(HMONITOR, RECT r) {
    // Ni la selección ni el texto a medio escribir salen en la copia: la capa del trazo en curso se vacía antes.
    for (Monitor& m : monitors_)
        if (m.canvas) m.canvas->ClearLive();
    g_gfx.Commit();
    DwmFlush();
    DwmFlush();
    int w = r.right - r.left, h = r.bottom - r.top;
    // Copia de GDI: compone lo que se ve, deja fuera las ventanas privadas y no crea otro dispositivo gráfico.
    std::vector<uint32_t> px;
    {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool ok = false;
        if (dib && mem) {
            HGDIOBJ old = SelectObject(mem, dib);
            ok = BitBlt(mem, 0, 0, w, h, screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
            SelectObject(mem, old);
        }
        ReleaseDC(nullptr, screen);
        if (mem) DeleteDC(mem);
        if (ok) {
            px.assign((uint32_t*)bits, (uint32_t*)bits + (size_t)w * h);
            for (uint32_t& p : px) p |= 0xFF000000;
        }
        if (dib) DeleteObject(dib);
    }
    bool ok = false;
    if (!px.empty()) {
        std::vector<uint8_t> png;
        bool havePng = EncodePng(px.data(), w, h, &png);
        for (int tries = 0; tries < 10 && !ok; ++tries) {
            ok = OpenClipboard(hwnd_);
            if (!ok) Sleep(20);
        }
        if (ok) {
            EmptyClipboard();  // avisa al dueño anterior (quizá esta misma ventana) con WM_DESTROYCLIPBOARD
            if (havePng) {
                // El PNG va ya; el mapa de bits (9 MB a 1080p) solo se hace si algún programa lo pide.
                HGLOBAL g = CopyToGlobal(png);
                if (g && !SetClipboardData(RegisterClipboardFormatW(L"PNG"), g)) GlobalFree(g);
                clipPng_ = std::move(png);
                clipW_ = w;
                clipH_ = h;
                SetClipboardData(CF_DIB, nullptr);
            } else {
                HGLOBAL g = MakeDib(px.data(), w, h);
                if (g && !SetClipboardData(CF_DIB, g)) GlobalFree(g);
            }
            CloseClipboard();
        }
    }
    RenderOverlay();
    g_gfx.Commit();
    Notify(Tx(ok ? S::Copied : S::CopyFailed), 2500);
    Log(ok ? "Copiado al portapapeles (%dx%d, PNG de %zu KB)" : "No se pudo copiar (%dx%d, %zu)", w, h, clipPng_.size() / 1024);
    return ok;
}

void App::RenderClipboardDib() {
    // Otro programa pide el mapa de bits de la última copia: se descomprime el PNG guardado.
    if (clipPng_.empty()) return;
    Com<IWICImagingFactory> wic;
    Com<IWICStream> stream;
    Com<IWICBitmapDecoder> dec;
    Com<IWICBitmapFrameDecode> frame;
    Com<IWICFormatConverter> conv;
    std::vector<uint32_t> px((size_t)clipW_ * clipH_);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory),
                                (void**)wic.put())) ||
        FAILED(wic->CreateStream(stream.put())) ||
        FAILED(stream->InitializeFromMemory(clipPng_.data(), (DWORD)clipPng_.size())) ||
        FAILED(wic->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, dec.put())) ||
        FAILED(dec->GetFrame(0, frame.put())) || FAILED(wic->CreateFormatConverter(conv.put())) ||
        FAILED(conv->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom)) ||
        FAILED(conv->CopyPixels(nullptr, (UINT)clipW_ * 4, (UINT)(px.size() * 4), (BYTE*)px.data()))) {
        Log("No se pudo preparar el mapa de bits del portapapeles");
        return;
    }
    HGLOBAL g = MakeDib(px.data(), clipW_, clipH_);
    if (g && !SetClipboardData(CF_DIB, g)) {
        GlobalFree(g);
        return;
    }
    clipPng_.clear();  // ya no hace falta: el mapa de bits queda hecho
    clipPng_.shrink_to_fit();
}

void App::ClipboardMessage(UINT m) {
    switch (m) {
    case WM_RENDERFORMAT:
        RenderClipboardDib();
        break;
    case WM_RENDERALLFORMATS:  // la app se cierra siendo dueña del portapapeles: se deja todo hecho
        if (OpenClipboard(hwnd_)) {
            if (GetClipboardOwner() == hwnd_) RenderClipboardDib();
            CloseClipboard();
        }
        break;
    case WM_DESTROYCLIPBOARD:
        clipPng_.clear();
        clipPng_.shrink_to_fit();
        break;
    }
}

// ---------------------------------------------------------------- cursor y teclado

HCURSOR App::Cursor() {
    // En la prueba, un cursor invisible: si Windows lo pinta por software (por ejemplo, mientras se comparte la
    // pantalla), saldría en las capturas justo donde se miden los píxeles.
    if (selftest_) return TestCursor();
    if (lz_.on) return LoadCursorW(nullptr, IDC_ARROW);  // en el zoom en vivo no se dibuja
    if (cropArmed_ || mirrorPick_) return LoadCursorW(nullptr, IDC_CROSS);
    switch (tool_) {
    case core::Tool::Text:
        return LoadCursorW(nullptr, IDC_IBEAM);
    case core::Tool::Laser:
        return nullptr;  // la punta del láser hace de puntero
    case core::Tool::Censor:
        return LoadCursorW(nullptr, IDC_CROSS);
    case core::Tool::Select: {
        POINT p;
        GetCursorPos(&p);
        if (Canvas* c = CanvasFor(drawSurface_)) {
            Pt lp = ToScene(c, c->ToLocal(p));
            int h = HandleAt(lp);
            if (h == 0 || h == 3) return LoadCursorW(nullptr, IDC_SIZENWSE);
            if (h == 1 || h == 2) return LoadCursorW(nullptr, IDC_SIZENESW);
            Box b = SelectionBox();
            int surface = SceneSurface(c);
            if (selSurface_ == surface && !b.Empty() && Inside(b, lp)) return LoadCursorW(nullptr, IDC_SIZEALL);
            if (Sc().HitTest(surface, lp, 6 * SceneScale(c))) return LoadCursorW(nullptr, IDC_HAND);
        }
        return LoadCursorW(nullptr, IDC_ARROW);
    }
    default:
        if (!cursor_) UpdateCursor();
        return cursor_ ? cursor_ : LoadCursorW(nullptr, IDC_CROSS);
    }
}

void App::UpdateCursor() {
    int surface = Drawing() ? drawSurface_ : 0;
    float w = WidthPxFor(surface);
    float d = tool_ == core::Tool::Highlighter ? w * 3 : tool_ == core::Tool::Eraser ? std::max(16.f, w * 3) : w;
    uint32_t color = tool_ == core::Tool::Eraser ? 0xFFFFFFFF : Color();
    int key = (int)std::lround(d * 4) * 1000 + colorIndex_ * 10 + (tool_ == core::Tool::Eraser ? 7 : 0);
    if (key != cursorKey_ || !cursor_) {
        HCURSOR old = cursor_;
        cursor_ = MakeWidthCursor(d, color);
        cursorKey_ = key;
        if (old) DestroyCursor(old);
    }
    if (Drawing()) {
        POINT p;
        GetCursorPos(&p);
        Canvas* c = CanvasFor(drawSurface_);
        if (c && WindowFromPoint(p) == c->Hwnd()) SetCursor(Cursor());
    }
}

bool App::Key(UINT vk) {
    if (lz_.on) {  // en el zoom en vivo, Esc sale y las demás teclas no hacen nada
        if (vk == VK_ESCAPE) StopLiveZoom(true);
        return true;
    }
    bool ctrl = CtrlDown(), shift = ShiftDown();
    if (editing_) {
        switch (vk) {
        case VK_ESCAPE: FinishText(); return true;
        case VK_BACK: edit_.Backspace(ctrl); break;
        case VK_DELETE: edit_.Delete(ctrl); break;
        case VK_LEFT: edit_.Left(ctrl); break;
        case VK_RIGHT: edit_.Right(ctrl); break;
        case VK_UP: edit_.Up(); break;
        case VK_DOWN: edit_.Down(); break;
        case VK_HOME: edit_.Home(); break;
        case VK_END: edit_.End(); break;
        case 'V':
            if (!ctrl || GetKeyState(VK_MENU) < 0) return false;  // AltGr no es Ctrl
            if (OpenClipboard(hwnd_)) {
                if (HANDLE hd = GetClipboardData(CF_UNICODETEXT)) {
                    if (auto* t = (const wchar_t*)GlobalLock(hd)) {
                        edit_.Insert(std::wstring(t));
                        GlobalUnlock(hd);
                    }
                }
                CloseClipboard();
            }
            break;
        default:
            return false;  // las letras llegan por WM_CHAR
        }
        RenderOverlay();
        g_gfx.Commit();
        return true;
    }
    if (GetKeyState(VK_MENU) < 0) return false;  // Alt y AltGr no son atajos de la pizarra
    switch (vk) {
    case VK_ESCAPE:
        // Cierra lo que esté abierto; si no hay nada, vuelve al ratón.
        if (radial_ && radial_->Visible()) radial_->Close();
        else if (bar_ && bar_->menu.Visible()) bar_->menu.Close();
        else if (mirrorPick_) EndMirrorPick();
        else if (cropArmed_) {
            cropArmed_ = false;
            UpdateCursor();
        } else if (!selected_.empty()) ClearSelection();
        else if (focusOn_) SetFocus(false);
        else if (CountdownOn()) StopCountdown();
        else if (space_ != Space::Screen) LeaveSpace();
        else LeaveDraw();
        return true;
    case VK_NEXT:
        if (space_ == Space::Board) NextPage();
        return space_ == Space::Board;
    case VK_PRIOR:
        if (space_ == Space::Board) PrevPage();
        return space_ == Space::Board;
    case 'Z':
        if (ctrl) Undo();
        return ctrl;
    case 'Y':
        if (ctrl) Redo();
        return ctrl;
    case 'D':
        if (ctrl) DuplicateSelection();
        return ctrl;
    case VK_DELETE:
        if (!selected_.empty()) DeleteSelection();
        else ClearAll();
        return true;
    }
    if (ctrl) {
        switch (vk) {
        case 'C': CopyScreen(shift); return true;
        case 'S': shift ? SavePng() : SaveSession(); return true;
        case 'O': OpenSession(); return true;
        }
        return false;
    }
    static const struct {
        UINT vk;
        core::Tool tool;
    } keys[] = {{'1', core::Tool::Pen},     {'2', core::Tool::Highlighter}, {'3', core::Tool::Arrow},  {'4', core::Tool::Rect},
                {'5', core::Tool::Number},  {'6', core::Tool::Focus},       {'O', core::Tool::Ellipse}, {'N', core::Tool::Line},
                {'X', core::Tool::Text},    {'E', core::Tool::Eraser},      {'V', core::Tool::Select}, {'L', core::Tool::Laser},
                {'C', core::Tool::Censor}};
    for (const auto& k : keys)
        if (vk == k.vk || (k.vk >= '1' && k.vk <= '6' && vk == VK_NUMPAD1 + (k.vk - '1'))) {
            if (k.tool == core::Tool::Focus && focusOn_) SetFocusRect(!focusRect_);  // 6 otra vez: círculo o rectángulo
            else SetTool(k.tool, false);
            return true;
        }
    if (vk == 'T') {
        SetTemporal(!temporal_);
        return true;
    }
    if (vk == 'P') {  // congelar la pantalla (o soltarla)
        ToggleFreeze();
        return true;
    }
    return false;
}
