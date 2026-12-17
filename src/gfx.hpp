#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>

namespace gfx {

struct RectF {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

struct DibSurface {
    HDC memDC = nullptr;
    HBITMAP hDib = nullptr;
    HBITMAP hOld = nullptr;
    void* bits = nullptr;
    int width = 0;
    int height = 0;

    ~DibSurface() { destroy(); }

    void destroy() {
        if (memDC) {
            if (hOld) {
                SelectObject(memDC, hOld);
                hOld = nullptr;
            }
            if (hDib) {
                DeleteObject(hDib);
                hDib = nullptr;
            }
            DeleteDC(memDC);
            memDC = nullptr;
        }
        bits = nullptr;
        width = height = 0;
    }

    bool ensure(HDC refDc, int w, int h) {
        if (w <= 0 || h <= 0) return false;
        if (memDC && hDib && width == w && height == h) return true;
        destroy();

        memDC = CreateCompatibleDC(refDc);
        if (!memDC) return false;

        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h; // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;

        hDib = CreateDIBSection(memDC, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!hDib || !bits) {
            destroy();
            return false;
        }
        hOld = static_cast<HBITMAP>(SelectObject(memDC, hDib));
        width = w;
        height = h;
        return true;
    }

    void blitTo(HDC dstDc) const {
        if (memDC && width > 0 && height > 0) {
            BitBlt(dstDc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
        }
    }
};

inline void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min(r * 2.0f, std::min(w, h));
    if (d <= 0.1f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline void fillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::Brush& br, float x, float y, float w, float h, float r) {
    Gdiplus::GraphicsPath path;
    addRoundedRect(path, x, y, w, h, r);
    g.FillPath(&br, &path);
}

inline void drawRoundedRect(Gdiplus::Graphics& g, const Gdiplus::Pen& pen, float x, float y, float w, float h, float r) {
    Gdiplus::GraphicsPath path;
    addRoundedRect(path, x, y, w, h, r);
    g.DrawPath(&pen, &path);
}

inline Gdiplus::Color scaleAlpha(Gdiplus::Color c, float factor) {
    int a = std::clamp(static_cast<int>(std::lround(c.GetA() * factor)), 0, 255);
    return Gdiplus::Color(static_cast<BYTE>(a), c.GetR(), c.GetG(), c.GetB());
}

inline void drawPushpin(Gdiplus::Graphics& g, float cx, float cy, Gdiplus::Color col, bool pinned) {
    Gdiplus::GraphicsState st = g.Save();
    g.TranslateTransform(cx, cy);
    g.RotateTransform(35.0f);

    Gdiplus::Pen pen(col, pinned ? 1.4f : 1.3f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::PointF body[4] = {
        {-2.3f, -4.4f},
        { 2.3f, -4.4f},
        { 2.8f,  0.4f},
        {-2.8f,  0.4f}
    };

    if (pinned) {
        Gdiplus::SolidBrush br(col);
        fillRoundedRect(g, br, -3.4f, -5.6f, 6.8f, 1.8f, 0.9f);
        g.FillPolygon(&br, body, 4);
        fillRoundedRect(g, br, -4.5f, 0.1f, 9.0f, 1.7f, 0.8f);
    } else {
        g.DrawLine(&pen, -3.1f, -4.6f, 3.1f, -4.6f);
        g.DrawPolygon(&pen, body, 4);
        g.DrawLine(&pen, -4.3f, 0.5f, 4.3f, 0.5f);
    }
    g.DrawLine(&pen, 0.0f, 1.2f, 0.0f, 5.8f);
    g.Restore(st);
}

// Draws a crisp classic alarm clock icon (dial + top ears + hands + feet)
inline void drawAlarmClock(Gdiplus::Graphics& g, float cx, float cy, Gdiplus::Color col) {
    Gdiplus::Pen pen(col, 1.3f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float dy = cy + 0.5f;
    // Main round clock dial
    g.DrawEllipse(&pen, cx - 4.4f, dy - 4.4f, 8.8f, 8.8f);
    // Two angled top alarm ears
    g.DrawLine(&pen, cx - 5.1f, dy - 3.6f, cx - 2.9f, dy - 5.8f);
    g.DrawLine(&pen, cx + 2.9f, dy - 5.8f, cx + 5.1f, dy - 3.6f);
    // Hands inside dial
    g.DrawLine(&pen, cx, dy, cx, dy - 2.3f);
    g.DrawLine(&pen, cx, dy, cx + 2.0f, dy + 0.6f);
    // Tiny bottom feet
    g.DrawLine(&pen, cx - 2.6f, dy + 4.1f, cx - 3.5f, dy + 5.4f);
    g.DrawLine(&pen, cx + 2.6f, dy + 4.1f, cx + 3.5f, dy + 5.4f);
}

} // namespace gfx
