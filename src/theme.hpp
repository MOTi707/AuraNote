#pragma once
#include "types.hpp"
#include <gdiplus.h>
#include <algorithm>
#include <cmath>

namespace theme {

struct Palette {
    bool dark = false;

    Gdiplus::Color glassTint{};
    Gdiplus::Color glassBorder{};
    Gdiplus::Color subtleShadow{};

    Gdiplus::Color cardBg{};
    COLORREF cardBgRgb = RGB(255, 255, 255);
    COLORREF textRgb = RGB(28, 28, 30);

    Gdiplus::Color segmentTrack{};
    Gdiplus::Color segmentThumb{};
    Gdiplus::Color hoverPill{};
    Gdiplus::Color divider{};

    Gdiplus::Color textPrimary{};
    Gdiplus::Color textSecondary{};
    Gdiplus::Color textMuted{};

    Gdiplus::Color accent{};
    Gdiplus::Color accentSoft{};
    Gdiplus::Color danger{};
    Gdiplus::Color pinBadgeBg{};
    Gdiplus::Color pinBadgeText{};
    Gdiplus::Color sensorStrip{};
};

inline Gdiplus::Color rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    BYTE ab = static_cast<BYTE>(std::clamp(static_cast<int>(std::lround(a * 255.0f)), 0, 255));
    return Gdiplus::Color(ab, r, g, b);
}

inline Gdiplus::Color accentColorFor(AccentColor ac, bool dark) {
    switch (ac) {
        case AccentColor::WarmYellow: return dark ? rgba(255, 214, 10) : rgba(188, 112, 0);
        case AccentColor::SkyBlue:    return dark ? rgba(10, 132, 255) : rgba(0, 122, 255);
        case AccentColor::MintGreen:  return dark ? rgba(48, 209, 88)  : rgba(36, 148, 68);
        case AccentColor::RosePink:   return dark ? rgba(255, 55, 95)  : rgba(218, 30, 72);
        default:                      return dark ? rgba(10, 132, 255) : rgba(0, 122, 255);
    }
}

inline Gdiplus::Color cardTintFor(AccentColor ac, bool dark) {
    if (!dark) {
        switch (ac) {
            case AccentColor::WarmYellow: return rgba(254, 248, 224, 0.86f);
            case AccentColor::SkyBlue:    return rgba(236, 245, 255, 0.86f);
            case AccentColor::MintGreen:  return rgba(236, 250, 242, 0.86f);
            case AccentColor::RosePink:   return rgba(254, 239, 244, 0.86f);
            default:                      return rgba(250, 250, 253, 0.84f);
        }
    } else {
        switch (ac) {
            case AccentColor::WarmYellow: return rgba(46, 42, 28, 0.88f);
            case AccentColor::SkyBlue:    return rgba(28, 38, 52, 0.88f);
            case AccentColor::MintGreen:  return rgba(26, 44, 35, 0.88f);
            case AccentColor::RosePink:   return rgba(48, 30, 36, 0.88f);
            default:                      return rgba(30, 31, 36, 0.85f);
        }
    }
}

inline Palette buildPalette(bool dark, AccentColor ac = AccentColor::SkyBlue) {
    Palette p;
    p.dark = dark;
    p.accent = accentColorFor(ac, dark);
    p.accentSoft = Gdiplus::Color(dark ? 52 : 32, p.accent.GetR(), p.accent.GetG(), p.accent.GetB());

    if (!dark) {
        p.glassTint    = rgba(248, 248, 252, 0.84f);
        p.glassBorder  = rgba(255, 255, 255, 0.85f);
        p.subtleShadow = rgba(0, 0, 0, 0.08f);
        p.cardBg       = rgba(255, 255, 255, 0.98f);
        p.cardBgRgb    = RGB(255, 255, 255);
        p.textRgb      = RGB(28, 28, 30);
        p.segmentTrack = rgba(118, 118, 128, 0.14f);
        p.segmentThumb = rgba(255, 255, 255, 0.98f);
        p.hoverPill    = rgba(0, 0, 0, 0.06f);
        p.divider      = rgba(60, 60, 67, 0.10f);
        p.textPrimary  = rgba(28, 28, 30, 1.0f);
        p.textSecondary= rgba(60, 60, 67, 0.72f);
        p.textMuted    = rgba(60, 60, 67, 0.44f);
        p.danger       = rgba(255, 59, 48, 1.0f);
        p.pinBadgeBg   = rgba(255, 149, 0, 0.15f);
        p.pinBadgeText = rgba(196, 102, 0, 1.0f);
        p.sensorStrip  = rgba(245, 245, 247, 0.90f);
    } else {
        p.glassTint    = rgba(30, 31, 36, 0.84f);
        p.glassBorder  = rgba(255, 255, 255, 0.14f);
        p.subtleShadow = rgba(0, 0, 0, 0.35f);
        p.cardBg       = rgba(42, 43, 49, 0.98f);
        p.cardBgRgb    = RGB(42, 43, 49);
        p.textRgb      = RGB(242, 242, 247);
        p.segmentTrack = rgba(118, 118, 128, 0.28f);
        p.segmentThumb = rgba(72, 72, 78, 0.96f);
        p.hoverPill    = rgba(255, 255, 255, 0.09f);
        p.divider      = rgba(235, 235, 245, 0.10f);
        p.textPrimary  = rgba(242, 242, 247, 1.0f);
        p.textSecondary= rgba(235, 235, 245, 0.68f);
        p.textMuted    = rgba(235, 235, 245, 0.40f);
        p.danger       = rgba(255, 69, 58, 1.0f);
        p.pinBadgeBg   = rgba(255, 159, 10, 0.22f);
        p.pinBadgeText = rgba(255, 179, 64, 1.0f);
        p.sensorStrip  = rgba(44, 45, 50, 0.90f);
    }
    return p;
}

} // namespace theme
