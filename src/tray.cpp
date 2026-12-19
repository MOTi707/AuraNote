#include "tray.hpp"
#include <shellapi.h>
#include <cstdint>
#include <vector>
#include <cmath>
#include <algorithm>

TrayIcon::~TrayIcon() {
    destroy();
}

HICON TrayIcon::createAppIcon() {
    // Programmatically render a crisp 32x32 ARGB Apple-style rounded note icon
    const int size = 32;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC hdcScreen = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdcScreen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdcScreen);
    if (!hColor || !bits) return LoadIconW(nullptr, IDI_APPLICATION);

    uint32_t* px = static_cast<uint32_t*>(bits);
    const float r = 7.5f;
    const float cx = 15.5f, cy = 15.5f, half = 13.5f;

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            float dx = std::max(0.0f, std::fabs(x - cx) - (half - r));
            float dy = std::max(0.0f, std::fabs(y - cy) - (half - r));
            float dist = std::sqrt(dx * dx + dy * dy) - r;
            float alpha = std::clamp(0.5f - dist, 0.0f, 1.0f);

            if (alpha <= 0.0f) {
                px[y * size + x] = 0;
                continue;
            }

            float t = static_cast<float>(y) / size;
            // Apple Notes inspired warm white body + soft amber/blue header band
            uint8_t R, G, B;
            if (y < 10) {
                R = static_cast<uint8_t>(255 - t * 20);
                G = static_cast<uint8_t>(195 - t * 20);
                B = static_cast<uint8_t>(38);
            } else {
                R = 250;
                G = 250;
                B = 252;
                // Subtle horizontal note lines
                if ((y == 15 || y == 20 || y == 25) && x >= 7 && x <= 24) {
                    R = 175; G = 185; B = 200;
                }
            }

            uint8_t A = static_cast<uint8_t>(alpha * 255.0f);
            // Premultiplied BGRA
            uint8_t pR = static_cast<uint8_t>((R * A) / 255);
            uint8_t pG = static_cast<uint8_t>((G * A) / 255);
            uint8_t pB = static_cast<uint8_t>((B * A) / 255);
            px[y * size + x] = (static_cast<uint32_t>(A) << 24) |
                               (static_cast<uint32_t>(pR) << 16) |
                               (static_cast<uint32_t>(pG) << 8) |
                               static_cast<uint32_t>(pB);
        }
    }

    HBITMAP hMask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(hMask);
    DeleteObject(hColor);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

bool TrayIcon::create(HWND ownerHwnd, const std::wstring& tooltip) {
    owner_ = ownerHwnd;
    tooltip_ = tooltip;
    if (!hIcon_) hIcon_ = createAppIcon();

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_TRAY_CALLBACK;
    nid.hIcon = hIcon_;
    wcsncpy_s(nid.szTip, tooltip_.c_str(), _TRUNCATE);

    added_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    if (added_) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
    return added_;
}

bool TrayIcon::recreate() {
    if (!owner_) return false;
    added_ = false;
    return create(owner_, tooltip_);
}

void TrayIcon::destroy() {
    if (added_ && owner_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = owner_;
        nid.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        added_ = false;
    }
    if (hIcon_) {
        DestroyIcon(hIcon_);
        hIcon_ = nullptr;
    }
}

bool TrayIcon::showBalloon(const std::wstring& title, const std::wstring& message) {
    if (!added_ || !owner_) return false;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, message.c_str(), _TRUNCATE);
    return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
}
