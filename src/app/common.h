// Utilidades comunes de la parte Windows: puntero COM, registro y rutas.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

// Coordenadas con signo de un LPARAM de ratón (como windowsx.h).
#define GET_X_LPARAM_SAFE(l) ((int)(short)LOWORD(l))
#define GET_Y_LPARAM_SAFE(l) ((int)(short)HIWORD(l))

template <class T> class Com {
public:
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    Com(Com&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    Com& operator=(Com&& o) noexcept {
        if (this != &o) { reset(); p_ = o.p_; o.p_ = nullptr; }
        return *this;
    }
    ~Com() { reset(); }
    void reset() { if (p_) { p_->Release(); p_ = nullptr; } }
    T** put() { reset(); return &p_; }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    template <class U> HRESULT as(Com<U>& out) const {
        return p_ ? p_->QueryInterface(__uuidof(U), (void**)out.put()) : E_POINTER;
    }

private:
    T* p_ = nullptr;
};

// Registro técnico en %APPDATA%\Pizarra\registro.txt. Nunca textos del usuario, imágenes ni títulos de ventanas.
void LogOpen();
void Log(const char* fmt, ...);
bool Failed(HRESULT hr, const char* what);  // registra si falla
#define HR(x) do { if (Failed((x), #x)) return false; } while (0)

std::wstring AppDataDir();  // %APPDATA%\Pizarra (se crea si no existe)
std::string ToUtf8(const std::wstring& w);
std::wstring FromUtf8(const std::string& s);
bool ReadFileUtf8(const std::wstring& path, std::string* out);
bool WriteFileUtf8(const std::wstring& path, const std::string& text);

double NowSeconds();  // reloj monótono

// Temporizadores contados, para comprobar que en reposo no queda ninguno activo.
void StartTimer(HWND h, UINT_PTR id, UINT ms);
void StopTimer(HWND h, UINT_PTR id);
int ActiveTimers();
HCURSOR TestCursor();      // cursor transparente para las pruebas de píxeles
bool ReduceAnimations();  // opción de Windows «Mostrar animaciones» apagada
void ForgetTimers(HWND h);  // la ventana se destruye: sus temporizadores se van con ella

// Contadores de trabajo gráfico, para medir el reposo.
struct Counters {
    long commits = 0;
    long draws = 0;        // pintados del lienzo
    long panelDraws = 0;   // pintados de la barra y demás paneles
    std::vector<double>* liveMs = nullptr;  // si la prueba lo pide: ms de trabajo de cada pintado del trazo en curso
};
extern Counters g_counters;
