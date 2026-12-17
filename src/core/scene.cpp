#include "core/scene.h"
#include "core/pressure.h"

#include <algorithm>
#include <cmath>

namespace core {

bool LeavesStroke(Tool t) {
    switch (t) {
    case Tool::Focus:
    case Tool::Eraser:
    case Tool::Select:
    case Tool::Laser:
    case Tool::Count:
        return false;
    default:
        return true;
    }
}

LayerId LayerOf(const Stroke& s) {
    if (s.tool == Tool::Censor) return LayerId::Censor;
    return s.temporal ? LayerId::Temporal : LayerId::Fixed;
}

float NumberRadius(float width) { return std::max(14.f, width * 2.2f + 9.f); }

static Box TwoPointBox(const Stroke& s) {
    return s.pts.size() >= 2 ? Normalized(s.pts.front(), s.pts.back()) : Bounds(s.pts);
}

Box StrokeBounds(const Stroke& s) {
    float m = MaxHalfWidth(s) + s.border + 2;
    switch (s.tool) {
    case Tool::Arrow:
        return Inflate(Bounds(s.pts), std::max(m, ArrowHeadLength(s.width) * 0.6f + s.border + 2));
    case Tool::Rect:
    case Tool::Ellipse:
    case Tool::Line:
        return Inflate(TwoPointBox(s), m);
    case Tool::Censor:
        return Inflate(TwoPointBox(s), 1);
    case Tool::Number: {
        if (s.pts.empty()) return {};
        float r = NumberRadius(s.width) + s.border + 2;
        Box b{s.pts[0].x - r, s.pts[0].y - r, s.pts[0].x + r, s.pts[0].y + r};
        if (s.pts.size() >= 2)
            b = Union(b, Inflate(Bounds({s.pts[0], s.pts.back()}), ArrowHeadLength(s.width) * 0.6f + s.border + 2));
        return b;
    }
    case Tool::Text: {
        if (s.pts.empty()) return {};
        float pad = s.border + 2 + (s.background ? s.fontSize * 0.35f : 0);
        return Inflate({s.pts[0].x, s.pts[0].y, s.pts[0].x + s.textW, s.pts[0].y + s.textH}, pad);
    }
    default:
        return Inflate(Bounds(s.pts), m);
    }
}

static float DistToPolyline(const std::vector<Pt>& pts, Pt p) {
    if (pts.empty()) return 1e9f;
    if (pts.size() == 1) return Dist(p, pts[0]);
    float d = 1e9f;
    for (size_t i = 1; i < pts.size(); ++i) d = std::min(d, DistToSegment(p, pts[i - 1], pts[i]));
    return d;
}

bool HitStroke(const Stroke& s, Pt p, float tol) {
    if (s.pts.empty()) return false;
    float half = s.width / 2 + s.border + tol;
    switch (s.tool) {
    case Tool::Rect: {
        Box b = TwoPointBox(s);
        bool inside = p.x >= b.l && p.x <= b.r && p.y >= b.t && p.y <= b.b;
        float edge = std::min({std::fabs(p.x - b.l), std::fabs(p.x - b.r), std::fabs(p.y - b.t), std::fabs(p.y - b.b)});
        if (inside) return edge <= half;
        Box o = Inflate(b, half);
        return p.x >= o.l && p.x <= o.r && p.y >= o.t && p.y <= o.b;
    }
    case Tool::Censor: {
        Box b = Inflate(TwoPointBox(s), tol);
        return p.x >= b.l && p.x <= b.r && p.y >= b.t && p.y <= b.b;
    }
    case Tool::Ellipse: {
        Box b = TwoPointBox(s);
        float cx = (b.l + b.r) / 2, cy = (b.t + b.b) / 2, rx = std::max(1.f, (b.r - b.l) / 2),
              ry = std::max(1.f, (b.b - b.t) / 2);
        float dx = p.x - cx, dy = p.y - cy;
        float k = std::sqrt(dx * dx / (rx * rx) + dy * dy / (ry * ry));
        if (k < 1e-4f) return std::min(rx, ry) <= half;
        // Distancia aproximada al borde: lo que falta para llegar a él en la dirección del centro.
        float len = std::hypot(dx, dy);
        return std::fabs(len - len / k) <= half;
    }
    case Tool::Line:
        return DistToSegment(p, s.pts.front(), s.pts.back()) <= half;
    case Tool::Number:
        if (Dist(p, s.pts[0]) <= NumberRadius(s.width) + s.border + tol) return true;
        return s.pts.size() >= 2 && DistToSegment(p, s.pts[0], s.pts.back()) <= half;
    case Tool::Text: {
        Box b = StrokeBounds(s);
        b = Inflate(b, tol);
        return p.x >= b.l && p.x <= b.r && p.y >= b.t && p.y <= b.b;
    }
    case Tool::Arrow:
        if (s.pts.size() >= 2 && Dist(p, s.pts.back()) <= ArrowHeadLength(s.width) * 0.6f + tol) return true;
        return DistToPolyline(s.pts, p) <= half;
    default:
        return DistToPolyline(s.pts, p) <= half;
    }
}

void MoveStroke(Stroke& s, Pt d) {
    for (Pt& p : s.pts) p = p + d;
}

void ScaleStroke(Stroke& s, Box from, Box to) {
    float fw = from.r - from.l, fh = from.b - from.t;
    float sx = fw > 0 ? (to.r - to.l) / fw : 1, sy = fh > 0 ? (to.b - to.t) / fh : 1;
    for (Pt& p : s.pts) p = {to.l + (p.x - from.l) * sx, to.t + (p.y - from.t) * sy};
    if (s.tool == Tool::Text) {
        // El texto no se deforma: escala por igual con el menor de los dos factores.
        float k = std::max(0.1f, std::min(std::fabs(sx), std::fabs(sy)));
        s.fontSize *= k;
        s.textW *= k;
        s.textH *= k;
    }
}

// ---------------------------------------------------------------- escena

void Scene::Insert(const Stroke& s, std::vector<Change>* changes) {
    auto it = std::lower_bound(strokes_.begin(), strokes_.end(), s.id,
                               [](const Stroke& a, uint32_t id) { return a.id < id; });
    strokes_.insert(it, s);
    if (changes) changes->push_back({s.surface, LayerOf(s), StrokeBounds(s)});
}

void Scene::Remove(uint32_t id, std::vector<Change>* changes) {
    auto it = std::lower_bound(strokes_.begin(), strokes_.end(), id,
                               [](const Stroke& a, uint32_t id) { return a.id < id; });
    if (it == strokes_.end() || it->id != id) return;
    if (changes) changes->push_back({it->surface, LayerOf(*it), StrokeBounds(*it)});
    strokes_.erase(it);
}

void Scene::Push(Entry e) {
    undo_.push_back(std::move(e));
    redo_.clear();
}

const Stroke* Scene::Find(uint32_t id) const {
    auto it = std::lower_bound(strokes_.begin(), strokes_.end(), id,
                               [](const Stroke& a, uint32_t id) { return a.id < id; });
    return it != strokes_.end() && it->id == id ? &*it : nullptr;
}

uint32_t Scene::Add(Stroke s, std::vector<Change>* changes) {
    if (s.tool == Tool::Censor) s.temporal = false;  // la censura no se desvanece
    s.id = nextId_++;
    Insert(s, changes);
    Push({{}, {s}});
    return s.id;
}

std::vector<uint32_t> Scene::AddMany(std::vector<Stroke> list, std::vector<Change>* changes) {
    std::vector<uint32_t> ids;
    if (list.empty()) return ids;
    for (Stroke& s : list) {
        if (s.tool == Tool::Censor) s.temporal = false;
        s.id = nextId_++;
        Insert(s, changes);
        ids.push_back(s.id);
    }
    Push({{}, std::move(list)});
    return ids;
}

bool Scene::RemoveIds(const std::vector<uint32_t>& ids, std::vector<Change>* changes) {
    Entry e;
    for (uint32_t id : ids)
        if (const Stroke* s = Find(id)) {
            e.removed.push_back(*s);
            Remove(id, changes);
        }
    if (e.removed.empty()) return false;
    Push(std::move(e));
    return true;
}

bool Scene::Modify(const std::vector<Stroke>& updated, std::vector<Change>* changes) {
    Entry e;
    for (const Stroke& n : updated) {
        const Stroke* old = Find(n.id);
        if (!old) continue;
        e.removed.push_back(*old);
        e.added.push_back(n);
    }
    if (e.added.empty()) return false;
    for (const Stroke& o : e.removed) Remove(o.id, changes);
    for (const Stroke& n : e.added) Insert(n, changes);
    Push(std::move(e));
    return true;
}

uint32_t Scene::Replace(uint32_t id, Stroke s, std::vector<Change>* changes) {
    const Stroke* old = Find(id);
    if (!old) return 0;
    Entry e;
    e.removed.push_back(*old);
    Remove(id, changes);
    if (s.tool == Tool::Censor) s.temporal = false;
    s.id = nextId_++;
    Insert(s, changes);
    e.added.push_back(s);
    Push(std::move(e));
    return s.id;
}

void Scene::Preview(const std::vector<Stroke>& updated, std::vector<Change>* changes) {
    for (const Stroke& n : updated) {
        if (!Find(n.id)) continue;
        Remove(n.id, changes);
        Insert(n, changes);
    }
}

void Scene::RecordModify(const std::vector<Stroke>& before) {
    Entry e;
    for (const Stroke& o : before)
        if (const Stroke* now = Find(o.id)) {
            e.removed.push_back(o);
            e.added.push_back(*now);
        }
    if (!e.added.empty()) Push(std::move(e));
}

void Scene::MergeLast(int n) {
    if (n < 2 || (int)undo_.size() < n) return;
    Entry merged;
    for (size_t i = undo_.size() - n; i < undo_.size(); ++i) {
        // Aplicar en orden: lo que una acción añade y la siguiente quita se compensa.
        for (const Stroke& r : undo_[i].removed) {
            auto it = std::find_if(merged.added.begin(), merged.added.end(), [&](const Stroke& a) { return a.id == r.id; });
            if (it != merged.added.end()) merged.added.erase(it);
            else merged.removed.push_back(r);
        }
        for (const Stroke& a : undo_[i].added) merged.added.push_back(a);
    }
    undo_.resize(undo_.size() - n);
    if (!merged.removed.empty() || !merged.added.empty()) undo_.push_back(std::move(merged));
}

bool Scene::Undo(std::vector<Change>* changes) {
    if (undo_.empty()) return false;
    Entry e = std::move(undo_.back());
    undo_.pop_back();
    for (const Stroke& s : e.added) Remove(s.id, changes);
    for (const Stroke& s : e.removed) Insert(s, changes);
    redo_.push_back(std::move(e));
    return true;
}

bool Scene::Redo(std::vector<Change>* changes) {
    if (redo_.empty()) return false;
    Entry e = std::move(redo_.back());
    redo_.pop_back();
    for (const Stroke& s : e.removed) Remove(s.id, changes);
    for (const Stroke& s : e.added) Insert(s, changes);
    undo_.push_back(std::move(e));
    return true;
}

bool Scene::ClearAll(std::vector<Change>* changes, bool withCensors, int onlySurface) {
    Entry e;
    bool any = false;
    for (auto it = strokes_.begin(); it != strokes_.end();) {
        if ((it->tool == Tool::Censor && !withCensors) || (onlySurface >= 0 && it->surface != onlySurface)) {
            ++it;
            continue;
        }
        if (changes) changes->push_back({it->surface, LayerOf(*it), StrokeBounds(*it)});
        if (!it->temporal) e.removed.push_back(*it);
        it = strokes_.erase(it);
        any = true;
    }
    // La tinta temporal borrada no vuelve: se quita también de su historial.
    if (onlySurface < 0) ExpireTemporal(nullptr);
    if (!e.removed.empty()) Push(std::move(e));
    return any;
}

void Scene::LoadStrokes(std::vector<Stroke> list, bool keepCensors, std::vector<Change>* changes) {
    Entry e;
    for (auto it = strokes_.begin(); it != strokes_.end();) {
        if (keepCensors && it->tool == Tool::Censor) {
            ++it;
            continue;
        }
        if (changes) changes->push_back({it->surface, LayerOf(*it), StrokeBounds(*it)});
        if (!it->temporal) e.removed.push_back(*it);
        it = strokes_.erase(it);
    }
    ExpireTemporal(nullptr);
    for (Stroke& s : list) {
        s.id = nextId_++;
        s.temporal = false;
        Insert(s, changes);
        e.added.push_back(s);
    }
    if (!e.removed.empty() || !e.added.empty()) Push(std::move(e));
}

void Scene::ExpireTemporal(std::vector<Change>* changes) {
    for (auto it = strokes_.begin(); it != strokes_.end();) {
        if (it->temporal) {
            if (changes) changes->push_back({it->surface, LayerOf(*it), StrokeBounds(*it)});
            it = strokes_.erase(it);
        } else {
            ++it;
        }
    }
    // Ni deshacer ni rehacer pueden devolver tinta temporal: se quita de todas las acciones.
    auto strip = [](std::vector<Entry>& list) {
        for (Entry& e : list) {
            auto temporal = [](const Stroke& s) { return s.temporal; };
            e.removed.erase(std::remove_if(e.removed.begin(), e.removed.end(), temporal), e.removed.end());
            e.added.erase(std::remove_if(e.added.begin(), e.added.end(), temporal), e.added.end());
        }
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [](const Entry& e) { return e.removed.empty() && e.added.empty(); }),
                   list.end());
    };
    strip(undo_);
    strip(redo_);
}

uint32_t Scene::HitTest(int surface, Pt p, float tol, bool includeCensors) const {
    for (auto it = strokes_.rbegin(); it != strokes_.rend(); ++it)
        if (it->surface == surface && (includeCensors || it->tool != Tool::Censor) && HitStroke(*it, p, tol))
            return it->id;
    return 0;
}

std::vector<uint32_t> Scene::InBox(int surface, Box b) const {
    std::vector<uint32_t> ids;
    for (const Stroke& s : strokes_) {
        if (s.surface != surface) continue;
        Box sb = StrokeBounds(s);
        if (sb.l >= b.l && sb.t >= b.t && sb.r <= b.r && sb.b <= b.b) ids.push_back(s.id);
    }
    return ids;
}

int Scene::NextNumber(int surface) const {
    std::vector<int> used;
    for (const Stroke& s : strokes_)
        if (s.tool == Tool::Number && s.surface == surface) used.push_back(s.number);
    std::sort(used.begin(), used.end());
    int n = 1;
    for (int u : used)
        if (u == n) ++n;
        else if (u > n) break;
    return n;
}

bool Scene::HasStrokes(int surface) const {
    return std::any_of(strokes_.begin(), strokes_.end(), [surface](const Stroke& s) { return s.surface == surface; });
}

bool Scene::HasTemporal() const {
    return std::any_of(strokes_.begin(), strokes_.end(), [](const Stroke& s) { return s.temporal; });
}

int Scene::CountCensors(int surface) const {
    int n = 0;
    for (const Stroke& s : strokes_) n += s.tool == Tool::Censor && (surface < 0 || s.surface == surface);
    return n;
}

int Scene::MaxSurface() const {
    int m = -1;
    for (const Stroke& s : strokes_) m = std::max(m, s.surface);
    return m;
}

}  // namespace core
