// Pruebas de integración (Pizarra.exe --prueba): dibuja de verdad, captura el monitor con
// Desktop Duplication y comprueba píxeles. No mueve el ratón ni pulsa teclas.
#pragma once
#include <string>

int RunSelfTest(const std::wstring& reportPath);
