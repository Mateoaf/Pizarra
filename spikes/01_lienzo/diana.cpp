// Diana: "otro proceso" que cuenta los clics que recibe. Lo lanza Spike.exe.
// Responde a WM_APP+1 con el número de clics. Se cierra sola cuando muere el proceso padre.
#include <windows.h>
#include <cwchar>
#include <cstdlib>

static long g_clicks = 0;

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_LBUTTONDOWN:
        ++g_clicks;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_APP + 1:
        return g_clicks;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        HBRUSH bg = CreateSolidBrush(RGB(20, 40, 120));
        FillRect(dc, &r, bg);
        DeleteObject(bg);
        HFONT f = CreateFontW(-26, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        HGDIOBJ old = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        wchar_t t[96];
        swprintf(t, 96, L"Diana (otro proceso) · clics: %ld", g_clicks);
        RECT tr = {16, r.bottom - 44, r.right - 16, r.bottom - 8};
        DrawTextW(dc, t, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(dc, old);
        DeleteObject(f);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    DWORD parentPid = cmd ? (DWORD)wcstoul(cmd, nullptr, 10) : 0;
    HANDLE parent = parentPid ? OpenProcess(SYNCHRONIZE, FALSE, parentPid) : nullptr;

    WNDCLASSW wc{};
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"PizarraDiana";
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"Diana", WS_POPUP | WS_BORDER | WS_VISIBLE,
                             100, 100, 900, 500, nullptr, nullptr, inst, nullptr);
    if (!h) return 1;

    for (;;) {
        DWORD r = MsgWaitForMultipleObjects(parent ? 1 : 0, &parent, FALSE, INFINITE, QS_ALLINPUT);
        if (parent && r == WAIT_OBJECT_0) break;  // el padre ha terminado
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}
