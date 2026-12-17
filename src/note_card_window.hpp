#pragma once
#include "types.hpp"
#include "anim.hpp"
#include "theme.hpp"
#include "gfx.hpp"
#include <windows.h>
#include <gdiplus.h>
#include <functional>
#include <memory>
#include <string>

struct NoteCardCallbacks {
    std::function<NoteItem*(const std::wstring& noteId)> getNote;
    std::function<void(const std::wstring& noteId)> onChanged;
    std::function<void(const std::wstring& noteId)> onClosed;
    std::function<bool()> isDark;
};

class NoteCardWindow {
public:
    NoteCardWindow(std::wstring noteId, NoteCardCallbacks cb);
    ~NoteCardWindow();

    bool create();
    void destroy();
    void refreshTheme();
    void syncTextFromModel();
    HWND hwnd() const { return hwnd_; }
    const std::wstring& noteId() const { return noteId_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMsg(UINT msg, WPARAM wParam, LPARAM lParam);

    void ensureResources();
    void discardResources();
    void layoutChildren();
    void render(HDC paintDc);
    void startAnimTimer();
    void stopAnimTimer();
    void stepAnimations(float dt);
    void updateEditColors();

    enum class HitZone { None, ColorDot, PinBtn, CloseBtn, DragHeader };
    HitZone hitTestHeader(POINT pt) const;
    void updateTooltip(HitZone hz);

    std::wstring noteId_;
    NoteCardCallbacks cb_;

    HWND hwnd_ = nullptr;
    HWND hEdit_ = nullptr;
    HWND hTooltip_ = nullptr;
    std::wstring lastTooltipText_;
    HFONT hFont_ = nullptr;
    HBRUSH hEditBrush_ = nullptr;
    COLORREF editBgRgb_ = RGB(255, 255, 255);
    COLORREF editTextRgb_ = RGB(28, 28, 30);

    gfx::DibSurface surface_;
    std::unique_ptr<Gdiplus::Font> titleFont_;

    HitZone hovered_ = HitZone::None;
    anim::SmoothFloat hoverDot_{0.0f, 0.0f, 16.0f};
    anim::SmoothFloat hoverPin_{0.0f, 0.0f, 16.0f};
    anim::SmoothFloat hoverClose_{0.0f, 0.0f, 16.0f};
    bool animTimerRunning_ = false;
    LARGE_INTEGER lastTick_{};
    bool suppressEditNotify_ = false;
    bool trackingMouse_ = false;
};
