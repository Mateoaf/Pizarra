// Trazos de todos los monitores e historial de deshacer y rehacer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/geom.h"

namespace core {

// Herramientas de la interfaz. Las que dejan trazo se guardan en Stroke::tool.
// El orden es el de los atajos 1..6 y el del archivo de ajustes: no cambiarlo.
enum class Tool : uint8_t {
    Pen, Highlighter, Arrow, Rect, Number, Focus,   // 1..6
    Ellipse, Line, Text, Eraser, Select, Laser, Censor,
    Count
};
bool LeavesStroke(Tool t);  // dibuja algo que se queda en el documento

// Capa del lienzo donde se pinta un trazo.
enum class LayerId : uint8_t { Fixed, Temporal, Censor };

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
    std::vector<float> pressure;  // lápiz: presión de cada punto (0..1), una por punto; vacío si no hay
    // Números: valor. pts[0] es el centro; si hay más puntos, una flecha sale hacia pts.back().
    int number = 0;
    // Texto: pts[0] es la esquina superior izquierda; el tamaño medido lo pone la app.
    std::wstring text;
    float fontSize = 0;
    bool mono = false, background = false;
    float textW = 0, textH = 0;
};

LayerId LayerOf(const Stroke& s);
// Zona que hay que repintar al añadir o quitar el trazo.
Box StrokeBounds(const Stroke& s);
float NumberRadius(float width);
// ¿El punto toca el trazo, con una tolerancia en píxeles?
bool HitStroke(const Stroke& s, Pt p, float tol);
// Desplaza o escala un trazo (la escala va de la caja `from` a la caja `to`).
void MoveStroke(Stroke& s, Pt d);
void ScaleStroke(Stroke& s, Box from, Box to);

struct Change {
    int surface;
    LayerId layer;
    Box box;
};

class Scene {
public:
    // Añade un trazo terminado. Devuelve su id.
    uint32_t Add(Stroke s, std::vector<Change>* changes);
    // Añade varios trazos en una sola acción (duplicar).
    std::vector<uint32_t> AddMany(std::vector<Stroke> s, std::vector<Change>* changes);
    // Quita trazos en una sola acción (borrador, suprimir la selección).
    bool RemoveIds(const std::vector<uint32_t>& ids, std::vector<Change>* changes);
    // Sustituye trazos por versiones nuevas con el mismo id (mover, redimensionar, cambiar color).
    bool Modify(const std::vector<Stroke>& updated, std::vector<Change>* changes);
    // Sustituye un trazo por otro nuevo (forma inteligente). Deshacer devuelve el original.
    uint32_t Replace(uint32_t id, Stroke s, std::vector<Change>* changes);
    // Mientras se arrastra una selección: cambia los trazos sin tocar el historial...
    void Preview(const std::vector<Stroke>& updated, std::vector<Change>* changes);
    // ...y al soltar, anota la acción completa (de `before` al estado actual de esos ids).
    void RecordModify(const std::vector<Stroke>& before);
    // Junta las últimas n acciones en una (el borrador, «Borrar todo» confirmado).
    void MergeLast(int n);
    bool Undo(std::vector<Change>* changes);
    bool Redo(std::vector<Change>* changes);
    // Borra todo (o solo una superficie, si onlySurface >= 0: una página de la pizarra). La tinta temporal se va
    // sin historial; el resto se puede deshacer. Las censuras solo se quitan si withCensors.
    bool ClearAll(std::vector<Change>* changes, bool withCensors = true, int onlySurface = -1);
    // Abrir una sesión: sustituye los trazos (salvo las censuras, si keepCensors) en una sola acción.
    void LoadStrokes(std::vector<Stroke> strokes, bool keepCensors, std::vector<Change>* changes);
    // La tinta temporal se ha desvanecido: sale del documento y del historial.
    void ExpireTemporal(std::vector<Change>* changes);

    const std::vector<Stroke>& Strokes() const { return strokes_; }
    const Stroke* Find(uint32_t id) const;
    // Trazo de más arriba que toca el punto (0 si ninguno).
    uint32_t HitTest(int surface, Pt p, float tol, bool includeCensors = true) const;
    std::vector<uint32_t> InBox(int surface, Box b) const;  // trazos cuya caja queda dentro
    int NextNumber(int surface) const;                       // el menor número libre
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    bool HasStrokes(int surface) const;
    bool HasTemporal() const;
    int CountCensors(int surface = -1) const;
    int MaxSurface() const;  // la mayor superficie con trazos (-1 si no hay ninguno)

private:
    // Una acción: deshacerla quita `added` y devuelve `removed`; rehacerla, al revés.
    struct Entry {
        std::vector<Stroke> removed, added;
    };
    void Insert(const Stroke& s, std::vector<Change>* changes);
    void Remove(uint32_t id, std::vector<Change>* changes);
    void Push(Entry e);

    std::vector<Stroke> strokes_;  // ordenados por id
    std::vector<Entry> undo_, redo_;
    uint32_t nextId_ = 1;
};

}  // namespace core
