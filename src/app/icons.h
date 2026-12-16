// Cursor con la vista previa del grosor e icono de la bandeja, generados con suavizado propio.
#pragma once
#include <cstdint>

#include "app/common.h"

HCURSOR MakeWidthCursor(float diameterPx, uint32_t argb);
HICON MakeAppIcon(int size);
