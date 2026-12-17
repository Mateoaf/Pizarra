#include "core/keys.h"

namespace core {

namespace {
// Códigos de tecla virtual (los de Windows, sin incluir windows.h).
enum : int {
    kBack = 0x08, kTab = 0x09, kReturn = 0x0D, kShift = 0x10, kControl = 0x11, kMenu = 0x12, kPause = 0x13,
    kCapital = 0x14, kEscape = 0x1B, kSpace = 0x20, kPrior = 0x21, kNext = 0x22, kEnd = 0x23, kHome = 0x24,
    kLeft = 0x25, kUp = 0x26, kRight = 0x27, kDown = 0x28, kSnapshot = 0x2C, kInsert = 0x2D, kDelete = 0x2E,
    kLWin = 0x5B, kRWin = 0x5C, kApps = 0x5D, kNumpad0 = 0x60, kMultiply = 0x6A, kAdd = 0x6B, kSubtract = 0x6D,
    kDecimal = 0x6E, kDivide = 0x6F, kF1 = 0x70, kF24 = 0x87, kNumLock = 0x90, kScroll = 0x91, kLShift = 0xA0,
    kRMenu = 0xA5,
};

std::wstring KeyName(const KeyPress& k, bool es) {
    int vk = k.vk;
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, (wchar_t)vk);
    if (vk >= kF1 && vk <= kF24) return L"F" + std::to_wstring(vk - kF1 + 1);
    if (vk >= kNumpad0 && vk <= kNumpad0 + 9) return L"Num " + std::to_wstring(vk - kNumpad0);
    switch (vk) {
    case kBack: return es ? L"Retroceso" : L"Backspace";
    case kTab: return L"Tab";
    case kReturn: return es ? L"Intro" : L"Enter";
    case kPause: return es ? L"Pausa" : L"Pause";
    case kEscape: return L"Esc";
    case kSpace: return es ? L"Espacio" : L"Space";
    case kPrior: return es ? L"RePág" : L"PgUp";
    case kNext: return es ? L"AvPág" : L"PgDn";
    case kEnd: return es ? L"Fin" : L"End";
    case kHome: return es ? L"Inicio" : L"Home";
    case kLeft: return L"←";
    case kUp: return L"↑";
    case kRight: return L"→";
    case kDown: return L"↓";
    case kSnapshot: return es ? L"Impr Pant" : L"PrtScn";
    case kInsert: return es ? L"Insert" : L"Ins";
    case kDelete: return es ? L"Supr" : L"Del";
    case kMultiply: return L"Num *";
    case kAdd: return L"Num +";
    case kSubtract: return L"Num -";
    case kDecimal: return L"Num .";
    case kDivide: return L"Num /";
    }
    // Puntuación (OEM): el carácter que lleva la tecla, si es visible.
    if (k.ch > 32 && k.ch != 127) {
        wchar_t c = k.ch;
        if (c >= L'a' && c <= L'z') c = (wchar_t)(c - 32);
        if (c == L'ñ') c = L'Ñ';
        if (c == L'ç') c = L'Ç';
        return std::wstring(1, c);
    }
    return L"";  // tecla sin nombre conocido: no se enseña
}
}  // namespace

bool IsModifierKey(int vk) {
    return vk == kShift || vk == kControl || vk == kMenu || vk == kLWin || vk == kRWin || vk == kCapital ||
           vk == kNumLock || vk == kScroll || vk == kApps || (vk >= kLShift && vk <= kRMenu) || vk == 0 || vk == 255;
}

std::wstring ShortcutText(const KeyPress& k, bool es) {
    if (k.altGr || IsModifierKey(k.vk)) return L"";
    if (!k.ctrl && !k.alt && !k.win) return L"";  // texto normal o Mayús + tecla: nunca
    std::wstring key = KeyName(k, es);
    if (key.empty()) return L"";
    std::wstring t;
    auto add = [&](const wchar_t* s) { t += s, t += L" + "; };
    if (k.win) add(L"Win");
    if (k.ctrl) add(L"Ctrl");
    if (k.alt) add(L"Alt");
    if (k.shift) add(es ? L"Mayús" : L"Shift");
    return t + key;
}

}  // namespace core
