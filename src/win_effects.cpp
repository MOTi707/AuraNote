#include "win_effects.hpp"
#include <dwmapi.h>
#include <uxtheme.h>
#include <commctrl.h>
#include <shellapi.h>

#ifndef DWMWA_TRANSITIONS_FORCEDISABLED
#define DWMWA_TRANSITIONS_FORCEDISABLED 3
#endif

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

#ifndef DWMWA_SYSTEMBACKDROP_TYPE
#define DWMWA_SYSTEMBACKDROP_TYPE 38
#endif

namespace win_effects {

namespace {

enum ACCENT_STATE {
    ACCENT_DISABLED = 0,
    ACCENT_ENABLE_GRADIENT = 1,
    ACCENT_ENABLE_TRANSPARENTGRADIENT = 2,
    ACCENT_ENABLE_BLURBEHIND = 3,
    ACCENT_ENABLE_ACRYLICBLURBEHIND = 4,
    ACCENT_ENABLE_HOSTBACKDROP = 5
};

struct ACCENT_POLICY {
    ACCENT_STATE AccentState;
    DWORD AccentFlags;
    DWORD GradientColor;
    DWORD AnimationId;
};

struct WINDOWCOMPOSITIONATTRIBDATA {
    DWORD Attrib;
    PVOID pvData;
    SIZE_T cbData;
};

using pfnSetWindowCompositionAttribute = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

} // namespace

bool isSystemDarkMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 1;
    DWORD cb = sizeof(val);
    RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<BYTE*>(&val), &cb);
    RegCloseKey(hKey);
    return val == 0;
}

bool resolveIsDark(ThemeMode mode) {
    if (mode == ThemeMode::Light) return false;
    if (mode == ThemeMode::Dark) return true;
    return isSystemDarkMode();
}

void applyFrostedGlass(HWND hwnd, bool dark) {
    if (!hwnd) return;

    // Extend DWM sheet of glass across entire client area so D2D premultiplied alpha composites cleanly
    MARGINS margins = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    BOOL darkFlag = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkFlag, sizeof(darkFlag));

    // Rounded corners (DWMWCP_ROUND = 2) on Win11
    DWORD cornerPref = 2;
    HRESULT hrCorner = DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
    if (FAILED(hrCorner)) {
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, 16, 16);
            SetWindowRgn(hwnd, rgn, TRUE);
        }
    }

    // Try Win11 native Acrylic system backdrop (DWMSBT_TRANSIENTWINDOW = 3)
    DWORD backdrop = 3;
    HRESULT hr = DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));

    if (FAILED(hr)) {
        // Fallback for Win10: SetWindowCompositionAttribute with Acrylic Blur
        HMODULE hUser = GetModuleHandleW(L"user32.dll");
        if (hUser) {
            auto setWCA = reinterpret_cast<pfnSetWindowCompositionAttribute>(
                reinterpret_cast<void*>(GetProcAddress(hUser, "SetWindowCompositionAttribute")));
            if (setWCA) {
                ACCENT_POLICY policy{};
                policy.AccentState = ACCENT_ENABLE_ACRYLICBLURBEHIND;
                policy.AccentFlags = 0x20 | 0x40 | 0x80 | 0x100;
                // AABBGGRR subtle tint
                policy.GradientColor = dark ? 0x9924252A : 0x99F7F7FA;
                WINDOWCOMPOSITIONATTRIBDATA data{19 /* WCA_ACCENT_POLICY */, &policy, sizeof(policy)};
                setWCA(hwnd, &data);
            }
        }
    }
}

void applyZOrderMode(HWND hwnd, ZOrderMode mode) {
    if (!hwnd) return;

    if (mode == ZOrderMode::AlwaysOnTop) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, 0);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        HWND hProgman = FindWindowW(L"Progman", nullptr);
        if (hProgman) {
            SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(hProgman));
        }
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void handleWindowPosChanging(HWND hwnd, WINDOWPOS* pos, ZOrderMode mode) {
    if (!pos) return;
    if (mode == ZOrderMode::AlwaysOnTop) {
        if (!(pos->flags & SWP_NOZORDER)) {
            pos->hwndInsertAfter = HWND_TOPMOST;
        }
    } else {
        if (!(pos->flags & SWP_NOZORDER)) {
            pos->hwndInsertAfter = HWND_BOTTOM;
        }
    }
}

static bool readHkcuDword(const wchar_t* subkey, const wchar_t* valueName, DWORD& outVal) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD val = 0, cb = sizeof(val), type = 0;
    LSTATUS st = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<BYTE*>(&val), &cb);
    RegCloseKey(hKey);
    if (st == ERROR_SUCCESS && type == REG_DWORD) {
        outVal = val;
        return true;
    }
    return false;
}

bool areSystemNotificationsEnabled() {
    DWORD val = 1;
    if (readHkcuDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications",
                      L"ToastEnabled", val) && val == 0) {
        return false;
    }
    if (readHkcuDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings",
                      L"NOC_GLOBAL_SETTING_TOASTS_ENABLED", val) && val == 0) {
        return false;
    }
    if (readHkcuDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                      L"EnableBalloonTips", val) && val == 0) {
        return false;
    }
    QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&quns))) {
        if (quns == QUNS_QUIET_TIME || quns == QUNS_PRESENTATION_MODE ||
            quns == QUNS_BUSY || quns == QUNS_RUNNING_D3D_FULL_SCREEN) {
            return false;
        }
    }
    return true;
}

void disableWindowTransitions(HWND hwnd) {
    if (!hwnd) return;
    BOOL disable = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disable, sizeof(disable));
}

float getDpiScale(HWND hwnd) {
    UINT dpi = 96;
    if (hwnd) {
        dpi = GetDpiForWindow(hwnd);
    }
    if (dpi == 0) dpi = 96;
    return static_cast<float>(dpi) / 96.0f;
}

namespace {

LRESULT CALLBACK OpaqueEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                        UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            if (rc.right > rc.left && rc.bottom > rc.top) {
                HDC hdcMem = nullptr;
                HPAINTBUFFER hbp = BeginBufferedPaint(hdc, &rc, BPBF_TOPDOWNDIB, nullptr, &hdcMem);
                if (hbp && hdcMem) {
                    HWND hParent = GetParent(hwnd);
                    HBRUSH hbr = hParent
                        ? reinterpret_cast<HBRUSH>(SendMessageW(hParent, WM_CTLCOLOREDIT,
                              reinterpret_cast<WPARAM>(hdcMem), reinterpret_cast<LPARAM>(hwnd)))
                        : nullptr;
                    if (!hbr) hbr = reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
                    FillRect(hdcMem, &rc, hbr);
                    DefSubclassProc(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdcMem), PRF_CLIENT);
                    BufferedPaintSetAlpha(hbp, nullptr, 255);
                    EndBufferedPaint(hbp, TRUE);
                } else {
                    DefSubclassProc(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdc), PRF_CLIENT | PRF_ERASEBKGND);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
            return r;
        }
        case WM_CHAR:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_PASTE:
        case WM_CUT:
        case WM_CLEAR:
        case WM_SETTEXT:
        case WM_VSCROLL:
        case WM_HSCROLL:
        case WM_LBUTTONUP: {
            LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
            InvalidateRect(hwnd, nullptr, FALSE);
            return r;
        }
        case WM_MOUSEMOVE: {
            LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
            if (wParam & MK_LBUTTON) InvalidateRect(hwnd, nullptr, FALSE);
            return r;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, OpaqueEditSubclassProc, uIdSubclass);
            break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

} // namespace

void attachOpaqueEditSubclass(HWND hEdit) {
    if (!hEdit) return;
    static bool bpInited = false;
    if (!bpInited) {
        BufferedPaintInit();
        bpInited = true;
    }
    SetWindowSubclass(hEdit, OpaqueEditSubclassProc, 99, 0);
}

} // namespace win_effects
