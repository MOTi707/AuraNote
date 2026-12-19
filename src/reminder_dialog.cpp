#include "reminder_dialog.hpp"
#include "win_effects.hpp"
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <ctime>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace {

enum {
    IDC_BTN_10M = 1001,
    IDC_BTN_30M = 1002,
    IDC_BTN_1H  = 1003,
    IDC_BTN_TMR = 1004,
    IDC_DATE_PICK = 1005,
    IDC_TIME_PICK = 1006,
    IDC_BTN_CLEAR = 1007,
    IDC_BTN_OK    = 1008,
    IDC_BTN_CANCEL= 1009
};

struct DialogState {
    ReminderResult result;
    HWND hDate = nullptr;
    HWND hTime = nullptr;
    HFONT hFont = nullptr;
    HBRUSH hBgBrush = nullptr;
    COLORREF bgRgb = RGB(255, 255, 255);
    COLORREF textRgb = RGB(28, 28, 30);
    bool dark = false;
    bool done = false;
};

int64_t systemTimeToEpoch(const SYSTEMTIME& st) {
    std::tm tmVal{};
    tmVal.tm_year = st.wYear - 1900;
    tmVal.tm_mon  = st.wMonth - 1;
    tmVal.tm_mday = st.wDay;
    tmVal.tm_hour = st.wHour;
    tmVal.tm_min  = st.wMinute;
    tmVal.tm_sec  = 0;
    tmVal.tm_isdst = -1;
    return static_cast<int64_t>(std::mktime(&tmVal));
}

SYSTEMTIME epochToSystemTime(int64_t sec) {
    std::time_t t = static_cast<std::time_t>(sec);
    std::tm tmVal{};
    localtime_s(&tmVal, &t);
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(tmVal.tm_year + 1900);
    st.wMonth = static_cast<WORD>(tmVal.tm_mon + 1);
    st.wDay = static_cast<WORD>(tmVal.tm_mday);
    st.wHour = static_cast<WORD>(tmVal.tm_hour);
    st.wMinute = static_cast<WORD>(tmVal.tm_min);
    st.wSecond = 0;
    return st;
}

LRESULT CALLBACK ReminderWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_ERASEBKGND:
            if (st && st->hBgBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                FillRect(hdc, &rc, st->hBgBrush);
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
            if (st && st->hBgBrush) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, st->textRgb);
                SetBkColor(hdc, st->bgRgb);
                return reinterpret_cast<LRESULT>(st->hBgBrush);
            }
            break;
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            int64_t now = static_cast<int64_t>(std::time(nullptr));
            if (id == IDC_BTN_10M) {
                st->result = {true, false, now + 600};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_30M) {
                st->result = {true, false, now + 1800};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_1H) {
                st->result = {true, false, now + 3600};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_TMR) {
                std::time_t t = static_cast<std::time_t>(now + 86400);
                std::tm tmVal{};
                localtime_s(&tmVal, &t);
                tmVal.tm_hour = 9; tmVal.tm_min = 0; tmVal.tm_sec = 0;
                st->result = {true, false, static_cast<int64_t>(std::mktime(&tmVal))};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_CLEAR) {
                st->result = {true, true, 0};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_OK) {
                SYSTEMTIME d{}, tm{};
                DateTime_GetSystemtime(st->hDate, &d);
                DateTime_GetSystemtime(st->hTime, &tm);
                d.wHour = tm.wHour;
                d.wMinute = tm.wMinute;
                d.wSecond = 0;
                st->result = {true, false, systemTimeToEpoch(d)};
                st->done = true;
                DestroyWindow(hwnd);
            } else if (id == IDC_BTN_CANCEL) {
                st->result = {false, false, 0};
                st->done = true;
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            if (st) {
                st->result = {false, false, 0};
                st->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

ReminderResult showReminderDialog(HWND parent, bool hasExisting, int64_t existingEpochSec, bool dark) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ReminderWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"AuraNoteReminderDlg";
        RegisterClassExW(&wc);
        reg = true;
    }

    float scale = win_effects::getDpiScale(parent);
    int w = static_cast<int>(310 * scale);
    int h = static_cast<int>(215 * scale);

    RECT pr{};
    GetWindowRect(parent, &pr);
    int x = pr.left + (pr.right - pr.left - w) / 2;
    int y = pr.top + (pr.bottom - pr.top - h) / 2;

    HMONITOR hMon = MonitorFromWindow(parent, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT wa{};
    if (GetMonitorInfoW(hMon, &mi)) wa = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (x < wa.left) x = wa.left + 12;
    if (y < wa.top) y = wa.top + 12;
    if (x + w > wa.right) x = wa.right - w - 12;
    if (y + h > wa.bottom) y = wa.bottom - h - 12;

    DialogState st;
    st.dark = dark;
    if (dark) {
        st.bgRgb = RGB(36, 37, 42);
        st.textRgb = RGB(242, 242, 247);
    }
    st.hBgBrush = CreateSolidBrush(st.bgRgb);

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"AuraNoteReminderDlg", L"设置提醒时间",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, w, h, parent, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (!dlg) {
        if (st.hBgBrush) DeleteObject(st.hBgBrush);
        return {};
    }
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    if (dark) {
        BOOL darkFlag = TRUE;
        DwmSetWindowAttribute(dlg, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkFlag, sizeof(darkFlag));
    }

    int fontH = -static_cast<int>(13 * scale);
    st.hFont = CreateFontW(fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    auto makeCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD style,
                        int cx, int cy, int cw, int ch, int id) -> HWND {
        HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style,
                                 static_cast<int>(cx * scale), static_cast<int>(cy * scale),
                                 static_cast<int>(cw * scale), static_cast<int>(ch * scale),
                                 dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                 GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st.hFont), TRUE);
        if (dark && wcscmp(cls, L"BUTTON") == 0) {
            SetWindowTheme(c, L"DarkMode_Explorer", nullptr);
        }
        return c;
    };

    makeCtrl(L"STATIC", L"快捷选择：", 0, 14, 12, 120, 20, 0);
    makeCtrl(L"BUTTON", L"10分钟后", BS_PUSHBUTTON, 14, 36, 65, 28, IDC_BTN_10M);
    makeCtrl(L"BUTTON", L"30分钟后", BS_PUSHBUTTON, 84, 36, 65, 28, IDC_BTN_30M);
    makeCtrl(L"BUTTON", L"1小时后",  BS_PUSHBUTTON, 154, 36, 65, 28, IDC_BTN_1H);
    makeCtrl(L"BUTTON", L"明早9点",  BS_PUSHBUTTON, 224, 36, 65, 28, IDC_BTN_TMR);

    makeCtrl(L"STATIC", L"自定义日期与时间：", 0, 14, 78, 180, 20, 0);
    st.hDate = makeCtrl(DATETIMEPICK_CLASSW, L"", DTS_SHORTDATEFORMAT, 14, 102, 155, 28, IDC_DATE_PICK);
    st.hTime = makeCtrl(DATETIMEPICK_CLASSW, L"", DTS_TIMEFORMAT | DTS_UPDOWN, 176, 102, 113, 28, IDC_TIME_PICK);

    int64_t initSec = hasExisting && existingEpochSec > 0 ? existingEpochSec : (static_cast<int64_t>(std::time(nullptr)) + 1800);
    SYSTEMTIME initSt = epochToSystemTime(initSec);
    DateTime_SetSystemtime(st.hDate, GDT_VALID, &initSt);
    DateTime_SetSystemtime(st.hTime, GDT_VALID, &initSt);

    if (hasExisting) {
        makeCtrl(L"BUTTON", L"清除提醒", BS_PUSHBUTTON, 14, 146, 76, 30, IDC_BTN_CLEAR);
    }
    makeCtrl(L"BUTTON", L"取消", BS_PUSHBUTTON, 150, 146, 66, 30, IDC_BTN_CANCEL);
    makeCtrl(L"BUTTON", L"确定", BS_DEFPUSHBUTTON, 222, 146, 68, 30, IDC_BTN_OK);

    EnableWindow(parent, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(parent, TRUE);
    SetForegroundWindow(parent);
    if (st.hFont) DeleteObject(st.hFont);
    if (st.hBgBrush) DeleteObject(st.hBgBrush);
    return st.result;
}
