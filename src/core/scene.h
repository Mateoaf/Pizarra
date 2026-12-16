// Trazos de todos los monitores e historial de deshacer y rehacer.
#pragma once
#include <cstdint>
#include <vector>

#include "core/geom.h"

namespace core {

enum class Tool : uint8_t { Pen, Highlighter, Arrow, Rect, Count };

struct Stroke {
    uint32_t id = 0;     // lo asigna Scene; los ids crecen y dan el orden de pintado
    int surface = 0;     // monitor (o página de pizarra) donde está
    Tool tool = Tool::Pen;
    uint32_t color = 0xFFFFD400;  // ARGB
    float width = 6;     // píxeles físicos
    float border = 2;    // borde de contraste, píxeles físicos (0 = sin borde)
    bool rounded = false;
    bool temporal = false;
    std::vector<Pt> pts;
};

// Zona que hay que repintar en la capa fija o en la temporal de un monitor.
Box StrokeBounds(const Stroke& s);

struct Change {
    int surface;
    bool temporal;
    Box box;
};

class Scene {
public:
    // Añade un trazo terminado. Devuelve su id.
    uint32_t Add(Stroke s, std::vector<Change>* changes);
    bool Undo(std::vector<Change>* changes);
    bool Redo(std::vector<Change>* changes);
    // Borra todo. La tinta temporal se va sin historial; el resto se puede deshacer.
    bool ClearAll(std::vector<Change>* changes);
    // La tinta temporal se ha desvanecido: sale del documento y del historial.
    void ExpireTemporal(std::vector<Change>* changes);

    const std::vector<Stroke>& Strokes() const { return strokes_; }
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    bool HasStrokes(int surface) const;
    bool HasTemporal() const;

private:
    struct Entry {
        enum Kind { AddKind, ClearKind } kind;
        std::vector<Stroke> strokes;
    };
    void Insert(const Stroke& s, std::vector<Change>* changes);
    void Remove(uint32_t id, std::vector<Change>* changes);

    std::vector<Stroke> strokes_;  // ordenados por id
    std::vector<Entry> undo_, redo_;
    uint32_t nextId_ = 1;
};

}  // namespace core
