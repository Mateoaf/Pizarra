// Punto de entrada. Pizarra.exe [--prueba [--informe archivo]]
#include "app/app.h"

#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Options opt;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--prueba") opt.selftest = true;
        else if (a == L"--informe" && i + 1 < argc) opt.report = argv[++i];
        else if (a == L"--ver-en-captura") opt.showInCapture = true;
    }
    if (argv) LocalFree(argv);
    return g_app.Run(opt);
}
