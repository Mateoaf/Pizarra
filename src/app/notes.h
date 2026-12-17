// Notas privadas: ventana excluida de la captura con un cuadro de texto de Windows.
// Solo recibe clics mientras se escribe; el resto del tiempo se lee a través de ella y los clics pasan.
#pragma once
#include <string>

#include "app/common.h"

class Notes {
public:
    ~Notes();
    // Oculta -> escribiendo -> leyendo -> escribiendo... Devuelve false si no se puede ocultar de la captura.
    bool Toggle(const std::wstring& path, const std::wstring& hotkey);
    bool Exists() const { return hwnd_ != nullptr; }
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    bool Editing() const { return editing_; }
    void SetEditing(bool on);
    void Close();  // guarda y se cierra
    HWND Hwnd() const { return hwnd_; }
    HWND EditHwnd() const { return edit_; }
    std::wstring Text() const;

private:
    static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l);
    static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l);
    bool Create();
    void Save();
    void UpdateFont();
    void UpdateTitle();

    HWND hwnd_ = nullptr, edit_ = nullptr, prevForeground_ = nullptr;
    WNDPROC editProc_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH bg_ = nullptr;
    std::wstring path_, hotkey_;
    bool editing_ = false, dirty_ = false, restoreFocus_ = true;
};
