// Pinta trazos con Direct2D. Las geometrías de los trazos terminados se guardan por id.
#pragma once
#include <d2d1_1.h>

#include <vector>

#include "core/scene.h"

// area: el trazo en curso solo se repinta en una zona pequeña; se construyen solo los tramos cercanos a ella.
void DrawStroke(ID2D1DeviceContext* dc, const core::Stroke& s, const core::Box* area = nullptr);
void KeepGeometryOf(const std::vector<core::Stroke>& strokes);  // libera la de los trazos que ya no están
void ReleaseRenderResources();    // pérdida del dispositivo o salida
uint32_t ContrastColor(uint32_t argb);

// Texto: mide la caja (textW, textH) y da la posición del cursor de escritura (local).
void MeasureText(core::Stroke& s);
D2D1_RECT_F CaretRect(const core::Stroke& s, size_t caret);
// Píxeles de texto «a 720p» para un grosor de referencia.
float TextSizeRef(int widthRef);

// Caja de la censura ajustada a píxeles enteros: no deja bordes semitransparentes.
core::Box CensorBox(const core::Stroke& s);
constexpr uint32_t kCensorBase = 0xFF232427, kCensorStripe = 0xFF2D2F33;

struct LaserPoint {
    core::Pt p;
    double t;
};
constexpr double kLaserLife = 0.35;  // segundos que dura la estela
void DrawLaser(ID2D1DeviceContext* dc, const std::vector<LaserPoint>& trail, double now, uint32_t color, float width);
core::Box LaserBounds(const std::vector<LaserPoint>& trail, float width);

void DrawSelectionFrame(ID2D1DeviceContext* dc, core::Box b, bool handles);
void DrawCropFrame(ID2D1DeviceContext* dc, core::Box b);
