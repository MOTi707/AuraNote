#include "main_window.hpp"
#include <commctrl.h>
#include <gdiplus.h>
#include <objbase.h>
#include <cstring>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    // Single-instance guard
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\AuraNoteSingleInstanceMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"AuraNoteMainWindow", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        }
        CloseHandle(hMutex);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gpInput;
    ULONG_PTR gpToken = 0;
    Gdiplus::GdiplusStartup(&gpToken, &gpInput, nullptr);

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_DATE_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    bool autostart = (pCmdLine && wcsstr(pCmdLine, L"--autostart") != nullptr);

    MainWindow app;
    int code = 0;
    if (app.init(autostart)) {
        code = app.runMessageLoop();
    }

    if (gpToken) Gdiplus::GdiplusShutdown(gpToken);
    CoUninitialize();
    if (hMutex) CloseHandle(hMutex);
    return code;
}
