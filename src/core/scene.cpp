#include "core/scene.h"

#include <algorithm>

namespace core {

Box StrokeBounds(const Stroke& s) {
    float m = s.width / 2 + s.border + 2;
    if (s.tool == Tool::Arrow) m = std::max(m, ArrowHeadLength(s.width) * 0.6f + s.border + 2);
    if (s.tool == Tool::Rect && s.pts.size() >= 2) return Inflate(Normalized(s.pts.front(), s.pts.back()), m);
    return Inflate(Bounds(s.pts), m);
}

static void Note(std::vector<Change>* changes, const Stroke& s) {
    if (changes) changes->push_back({s.surface, s.temporal, StrokeBounds(s)});
}

void Scene::Insert(const Stroke& s, std::vector<Change>* changes) {
    auto it = std::lower_bound(strokes_.begin(), strokes_.end(), s.id,
                               [](const Stroke& a, uint32_t id) { return a.id < id; });
    strokes_.insert(it, s);
    Note(changes, s);
}

void Scene::Remove(uint32_t id, std::vector<Change>* changes) {
    auto it = std::find_if(strokes_.begin(), strokes_.end(), [id](const Stroke& a) { return a.id == id; });
    if (it == strokes_.end()) return;
    Note(changes, *it);
    strokes_.erase(it);
}

uint32_t Scene::Add(Stroke s, std::vector<Change>* changes) {
    s.id = nextId_++;
    Insert(s, changes);
    undo_.push_back({Entry::AddKind, {s}});
    redo_.clear();
    return s.id;
}

bool Scene::Undo(std::vector<Change>* changes) {
    if (undo_.empty()) return false;
    Entry e = std::move(undo_.back());
    undo_.pop_back();
    if (e.kind == Entry::AddKind)
        Remove(e.strokes[0].id, changes);
    else
        for (const Stroke& s : e.strokes) Insert(s, changes);
    redo_.push_back(std::move(e));
    return true;
}

bool Scene::Redo(std::vector<Change>* changes) {
    if (redo_.empty()) return false;
    Entry e = std::move(redo_.back());
    redo_.pop_back();
    if (e.kind == Entry::AddKind)
        Insert(e.strokes[0], changes);
    else
        for (const Stroke& s : e.strokes) Remove(s.id, changes);
    undo_.push_back(std::move(e));
    return true;
}

bool Scene::ClearAll(std::vector<Change>* changes) {
    if (strokes_.empty()) return false;
    Entry e{Entry::ClearKind, {}};
    for (const Stroke& s : strokes_) {
        Note(changes, s);
        if (!s.temporal) e.strokes.push_back(s);
    }
    strokes_.clear();
    // La tinta temporal borrada no vuelve: se quita también de su historial.
    ExpireTemporal(nullptr);
    if (!e.strokes.empty()) {
        undo_.push_back(std::move(e));
        redo_.clear();
    }
    return true;
}

void Scene::ExpireTemporal(std::vector<Change>* changes) {
    for (auto it = strokes_.begin(); it != strokes_.end();) {
        if (it->temporal) {
            Note(changes, *it);
            it = strokes_.erase(it);
        } else {
            ++it;
        }
    }
    auto temporalAdd = [](const Entry& e) { return e.kind == Entry::AddKind && e.strokes[0].temporal; };
    undo_.erase(std::remove_if(undo_.begin(), undo_.end(), temporalAdd), undo_.end());
    redo_.erase(std::remove_if(redo_.begin(), redo_.end(), temporalAdd), redo_.end());
}

bool Scene::HasStrokes(int surface) const {
    return std::any_of(strokes_.begin(), strokes_.end(), [surface](const Stroke& s) { return s.surface == surface; });
}

bool Scene::HasTemporal() const {
    return std::any_of(strokes_.begin(), strokes_.end(), [](const Stroke& s) { return s.temporal; });
}

}  // namespace core
