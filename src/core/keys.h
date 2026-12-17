// «Mostrar atajos»: decide qué combinación se enseña y con qué texto. Solo combinaciones con Ctrl, Alt o Win:
// nunca texto normal (podría ser una contraseña), ni Mayús + letra, ni lo que se escribe con AltGr.
// No guarda nada: cada pulsación se decide y se olvida.
#pragma once
#include <string>

namespace core {

struct KeyPress {
    int vk = 0;            // código de tecla virtual de Windows
    wchar_t ch = 0;        // carácter de la tecla sin modificadores (teclas de puntuación), 0 si no tiene
    bool ctrl = false, alt = false, shift = false, win = false;
    bool altGr = false;    // Alt derecho pulsado: en el teclado español es AltGr y escribe caracteres
};

bool IsModifierKey(int vk);
// Texto de la burbuja («Ctrl + Mayús + S»), o vacío si esta pulsación no se enseña.
std::wstring ShortcutText(const KeyPress& k, bool spanish);

}  // namespace core
