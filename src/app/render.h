// Pinta un trazo con Direct2D. Las geometrías de los trazos terminados se guardan por id.
#pragma once
#include <d2d1_1.h>

#include "core/scene.h"

void DrawStroke(ID2D1DeviceContext* dc, const core::Stroke& s);
void KeepGeometryOf(const std::vector<core::Stroke>& strokes);  // libera la de los trazos que ya no están
void ReleaseRenderResources();    // pérdida del dispositivo o salida
uint32_t ContrastColor(uint32_t argb);
