#pragma once
#include <windows.h>
#include <string>

constexpr UINT WM_TRAY_CALLBACK = WM_APP + 101;

class TrayIcon {
public:
    ~TrayIcon();
    bool create(HWND ownerHwnd, const std::wstring& tooltip);
    bool recreate();
    void destroy();
    bool showBalloon(const std::wstring& title, const std::wstring& message);
    HICON icon() const { return hIcon_; }

private:
    static HICON createAppIcon();

    HWND owner_ = nullptr;
    HICON hIcon_ = nullptr;
    std::wstring tooltip_;
    bool added_ = false;
};
