// Sesiones editables en JSON: anotaciones de la pantalla (por monitor) y páginas de la pizarra.
#pragma once
#include <string>
#include <vector>

#include "core/scene.h"

namespace core {

struct SessionMonitor {
    int id = 0;        // superficie en la sesión
    std::string name;  // nombre del dispositivo (\\.\DISPLAY1)
    int w = 0, h = 0;  // píxeles físicos
};

struct Session {
    std::vector<SessionMonitor> monitors;
    std::vector<Stroke> screen;  // surface = id del monitor
    std::vector<Stroke> board;   // surface = página (0, 1, ...)
    int pages = 1;
    int boardW = 0, boardH = 0;  // tamaño del monitor donde se dibujó la pizarra
};

// La tinta temporal no se guarda: es pasajera por definición.
std::string SessionToJson(const Session& s);
// Rechaza lo que no sea una sesión de Pizarra; ignora los trazos que no se entiendan (y los cuenta).
bool SessionFromJson(const std::string& text, Session* out, std::string* error, int* skipped = nullptr);

// Monitor actual donde va un monitor guardado: el del mismo nombre; si no, el de la misma posición en la lista;
// si no, el primero. Devuelve el índice en `now` (-1 si `now` está vacío).
int MatchMonitor(const SessionMonitor& saved, int savedIndex, const std::vector<SessionMonitor>& now);
// Lleva un trazo de un monitor de w x h a otro, con la misma escala en los dos ejes y centrado.
void FitStroke(Stroke& s, int fromW, int fromH, int toW, int toH);

}  // namespace core
