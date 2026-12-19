#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <memory>
#include <functional>
#include "gfx.hpp"
#include "anim.hpp"

struct ReminderToastCallbacks {
    std::function<void(const std::wstring& todoId)> onMarkDone;
    std::function<void(const std::wstring& todoId, int snoozeSec)> onSnooze;
    std::function<void(const std::wstring& todoId)> onClosed;
};

class ReminderToastWindow {
public:
    ReminderToastWindow(std::wstring todoId, std::wstring text, int64_t epochSec,
                        bool dark, int slotIndex, ReminderToastCallbacks cb, HWND anchorHwnd = nullptr);
    ~ReminderToastWindow();

    bool create();
    void destroy();
    void refreshTheme(bool dark);
    void setSlotIndex(int slotIndex);
    HWND hwnd() const { return hwnd_; }
    const std::wstring& todoId() const { return todoId_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMsg(UINT msg, WPARAM wParam, LPARAM lParam);

    enum class HitZone { None, DoneBtn, SnoozeBtn, CloseBtn };
    HitZone hitTest(POINT pt) const;

    void ensureResources();
    void render(HDC paintDc);
    void startAnim();
    void stopAnim();
    void stepAnim(float dt);
    void updateWindowPos();

    std::wstring todoId_;
    std::wstring text_;
    std::wstring timeStr_;
    bool dark_ = false;
    int slotIndex_ = 0;
    HWND anchorHwnd_ = nullptr;
    ReminderToastCallbacks cb_;

    HWND hwnd_ = nullptr;
    gfx::DibSurface surface_;
    std::unique_ptr<Gdiplus::Font> fontTitle_;
    std::unique_ptr<Gdiplus::Font> fontBody_;
    std::unique_ptr<Gdiplus::Font> fontBtn_;
    float builtScale_ = 0.0f;

    HitZone hovered_ = HitZone::None;
    bool trackingMouse_ = false;
    bool animRunning_ = false;
    bool closing_ = false;
    LARGE_INTEGER lastTick_{};
    anim::SmoothFloat slide_{0.0f, 1.0f, 16.0f};
    anim::SmoothFloat hoverDone_{0.0f, 0.0f, 18.0f};
    anim::SmoothFloat hoverSnooze_{0.0f, 0.0f, 18.0f};
    anim::SmoothFloat hoverClose_{0.0f, 0.0f, 18.0f};

    gfx::RectF doneRect_{};
    gfx::RectF snoozeRect_{};
    gfx::RectF closeRect_{};

    static constexpr float CARD_W = 324.0f;
    static constexpr float CARD_H = 112.0f;
};
