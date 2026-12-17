#include "app/notes.h"

#include <dwmapi.h>

#include "app/app.h"
#include "app/text.h"

namespace {
const wchar_t kClass[] = L"PizarraNotas";
constexpr COLORREF kBg = RGB(30, 31, 34), kFg = RGB(232, 232, 232);
constexpr UINT_PTR kSaveTimer = 1;
}  // namespace

Notes::~Notes() { Close(); }

bool Notes::Create() {
    static bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        return RegisterClassW(&wc) != 0;
    }();
    (void)registered;
    // A la derecha del monitor del cursor, salvo que haya una posición guardada.
    POINT cur;
    GetCursorPos(&cur);
    HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    UINT dpi = 96;
    {
        HDC dc = GetDC(nullptr);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
    }
    RECT r;
    if (!g_app.NotesRect(&r)) {
        int w = MulDiv(380, dpi, 96), h = MulDiv(440, dpi, 96), m = MulDiv(24, dpi, 96);
        r = {mi.rcWork.right - w - m, mi.rcWork.top + m * 4, mi.rcWork.right - m, mi.rcWork.top + m * 4 + h};
    }
    hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                            r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr),
                            this);
    if (!hwnd_) {
        Log("CreateWindowEx(notas) falló: %lu", GetLastError());
        return false;
    }
    // Antes de enseñarla: si no se puede ocultar de la captura, no se abre.
    if (!g_showPanelsInCapture && !SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE)) {
        Log("Notas: SetWindowDisplayAffinity falló (%lu); no se abren", GetLastError());
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        return false;
    }
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    bg_ = CreateSolidBrush(kBg);
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN |
                                                ES_NOHIDESEL,
                            0, 0, 10, 10, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!edit_) return false;
    SetWindowLongPtrW(edit_, GWLP_USERDATA, (LONG_PTR)this);
    editProc_ = (WNDPROC)SetWindowLongPtrW(edit_, GWLP_WNDPROC, (LONG_PTR)EditProc);
    SendMessageW(edit_, EM_SETLIMITTEXT, 1 << 20, 0);
    UpdateFont();
    std::string text;
    if (ReadFileUtf8(path_, &text)) {
        std::wstring w = FromUtf8(text), t;
        for (size_t i = 0; i < w.size(); ++i) {  // el cuadro de texto quiere \r\n
            if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) t += L'\r';
            t += w[i];
        }
        SetWindowTextW(edit_, t.c_str());
    }
    dirty_ = false;
    RECT cr;
    GetClientRect(hwnd_, &cr);
    MoveWindow(edit_, 0, 0, cr.right, cr.bottom, FALSE);
    return true;
}

bool Notes::Toggle(const std::wstring& path, const std::wstring& hotkey) {
    path_ = path;
    hotkey_ = hotkey;
    if (!hwnd_) {
        if (!Create()) {
            Close();
            return false;
        }
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        SetEditing(true);
        Log("Notas privadas abiertas");
        return true;
    }
    SetEditing(!editing_);
    return true;
}

void Notes::SetEditing(bool on) {
    if (!hwnd_) return;
    editing_ = on;
    LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    const LONG_PTR tl = WS_EX_TRANSPARENT | WS_EX_LAYERED;
    if (on) {
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex & ~tl);
        HWND fg = GetForegroundWindow();
        if (fg && fg != hwnd_) prevForeground_ = fg;
        SetForegroundWindow(hwnd_);
        SetFocus(edit_);
        if (GetForegroundWindow() != hwnd_) Log("Notas: Windows no les ha dado el teclado");
    } else {
        // Leyendo: algo translúcida y los clics pasan a lo que hay debajo.
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex | tl);
        SetLayeredWindowAttributes(hwnd_, 0, 215, LWA_ALPHA);
        Save();
        if (restoreFocus_ && GetForegroundWindow() == hwnd_ && prevForeground_ && IsWindow(prevForeground_))
            SetForegroundWindow(prevForeground_);
        prevForeground_ = nullptr;
    }
    restoreFocus_ = true;
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    UpdateTitle();
}

void Notes::UpdateTitle() {
    std::wstring t = Tx(S::NotesTitle);
    if (editing_) t += L" · " + Fmt(S::NotesCue, hotkey_);
    SetWindowTextW(hwnd_, t.c_str());
}

void Notes::UpdateFont() {
    UINT dpi = GetDpiForWindow(hwnd_);
    HFONT f = CreateFontW(-MulDiv(11, (int)dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    SendMessageW(edit_, WM_SETFONT, (WPARAM)f, TRUE);
    int m = MulDiv(10, (int)dpi, 96);
    SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(m, m));
    if (font_) DeleteObject(font_);
    font_ = f;
}

std::wstring Notes::Text() const {
    if (!edit_) return {};
    int n = GetWindowTextLengthW(edit_);
    std::wstring t((size_t)n + 1, L'\0');
    GetWindowTextW(edit_, t.data(), n + 1);
    t.resize((size_t)n);
    return t;
}

void Notes::Save() {
    if (!hwnd_ || !dirty_) return;
    KillTimer(hwnd_, kSaveTimer);
    if (WriteFileUtf8(path_, ToUtf8(Text()))) dirty_ = false;
    else Log("No se pudieron guardar las notas");  // nunca su contenido
}

void Notes::Close() {
    if (!hwnd_) return;
    Save();
    KillTimer(hwnd_, kSaveTimer);
    RECT r;
    if (GetWindowRect(hwnd_, &r)) g_app.SetNotesRect(r);
    bool restore = editing_ && GetForegroundWindow() == hwnd_ && prevForeground_ && IsWindow(prevForeground_);
    HWND prev = prevForeground_;
    HWND h = hwnd_;
    hwnd_ = nullptr;
    edit_ = nullptr;
    editing_ = false;
    DestroyWindow(h);
    if (restore) SetForegroundWindow(prev);
    if (font_) DeleteObject(font_);
    if (bg_) DeleteObject(bg_);
    font_ = nullptr;
    bg_ = nullptr;
    Log("Notas privadas cerradas");
}

LRESULT CALLBACK Notes::EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* self = (Notes*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_KEYDOWN && self) {
        if (w == VK_ESCAPE) {
            self->SetEditing(false);
            return 0;
        }
        if (w == 'A' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0) {
            SendMessageW(h, EM_SETSEL, 0, -1);
            return 0;
        }
    }
    if (m == WM_CHAR && w == 1) return 0;  // Ctrl+A sin pitido
    return CallWindowProcW(self ? self->editProc_ : DefWindowProcW, h, m, w, l);
}

LRESULT CALLBACK Notes::Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto* self = (Notes*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self || self->hwnd_ != h) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_SIZE:
        if (self->edit_) MoveWindow(self->edit_, 0, 0, LOWORD(l), HIWORD(l), TRUE);
        return 0;
    case WM_SETFOCUS:
        if (self->edit_) SetFocus(self->edit_);
        return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)w, kFg);
        SetBkColor((HDC)w, kBg);
        return (LRESULT)self->bg_;
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, self->bg_);
        return 1;
    }
    case WM_COMMAND:
        if (HIWORD(w) == EN_CHANGE) {
            // Se guarda sola un segundo después de dejar de escribir (el temporizador solo existe tras cambios).
            self->dirty_ = true;
            SetTimer(h, kSaveTimer, 1000, nullptr);
        }
        return 0;
    case WM_TIMER:
        if (w == kSaveTimer) self->Save();
        return 0;
    case WM_ACTIVATE:
        // Otra ventana toma el foco: se deja de escribir sin devolvérselo a nadie.
        if (LOWORD(w) == WA_INACTIVE && self->editing_) {
            self->restoreFocus_ = false;
            self->SetEditing(false);
        }
        return 0;
    case WM_DPICHANGED: {
        auto* r = (RECT*)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        self->UpdateFont();
        return 0;
    }
    case WM_CLOSE:
        PostMessageW(g_app.MainWindow(), WM_APP_CLOSED, 1, 0);  // la app la destruye fuera de este mensaje
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
