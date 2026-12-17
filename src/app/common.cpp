#include "app/common.h"

#include <shlobj.h>

#include <cstdarg>
#include <cstdio>
#include <set>
#include <utility>

Counters g_counters;
static FILE* g_log;

std::wstring AppDataDir() {
    static std::wstring dir;
    if (!dir.empty()) return dir;
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) {
        dir = std::wstring(p) + L"\\Pizarra";
        CoTaskMemFree(p);
    } else {
        dir = L".";
    }
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void LogOpen() {
    if (!g_log) g_log = _wfopen((AppDataDir() + L"\\registro.txt").c_str(), L"w");
}

void Log(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    OutputDebugStringA(b);
    OutputDebugStringA("\n");
    if (!g_log) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log, "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, b);
    fflush(g_log);
}

bool Failed(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return false;
    Log("ERROR 0x%08lX en %s", (unsigned long)hr, what);
    return true;
}

std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring FromUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

bool ReadFileUtf8(const std::wstring& path, std::string* out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    if (size.QuadPart > 16 * 1024 * 1024) { CloseHandle(f); return false; }
    out->assign((size_t)size.QuadPart, 0);
    DWORD got = 0;
    bool ok = ReadFile(f, out->data(), (DWORD)size.QuadPart, &got, nullptr) && got == size.QuadPart;
    CloseHandle(f);
    if (out->size() >= 3 && (unsigned char)(*out)[0] == 0xEF) out->erase(0, 3);  // BOM
    return ok;
}

bool WriteFileUtf8(const std::wstring& path, const std::string& text) {
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = WriteFile(f, text.data(), (DWORD)text.size(), &put, nullptr) && put == text.size();
    CloseHandle(f);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

double NowSeconds() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / freq.QuadPart;
}

static std::set<std::pair<HWND, UINT_PTR>> g_timers;

void StartTimer(HWND h, UINT_PTR id, UINT ms) {
    SetTimer(h, id, ms, nullptr);
    g_timers.insert({h, id});
}

void StopTimer(HWND h, UINT_PTR id) {
    KillTimer(h, id);
    g_timers.erase({h, id});
}

int ActiveTimers() { return (int)g_timers.size(); }

bool ReduceAnimations() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return !on;
}

HCURSOR TestCursor() {
    static HCURSOR c = [] {
        BYTE andMask[32 * 4], xorMask[32 * 4];
        memset(andMask, 0xFF, sizeof andMask);  // todo transparente
        memset(xorMask, 0, sizeof xorMask);
        return CreateCursor(GetModuleHandleW(nullptr), 0, 0, 32, 32, andMask, xorMask);
    }();
    return c;
}

void ForgetTimers(HWND h) {
    for (auto it = g_timers.begin(); it != g_timers.end();)
        it = it->first == h ? g_timers.erase(it) : std::next(it);
}
