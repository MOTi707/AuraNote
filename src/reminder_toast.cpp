#include "reminder_toast.hpp"
#include "theme.hpp"
#include "win_effects.hpp"
#include "sound.hpp"
#include <windowsx.h>
#include <ctime>
#include <algorithm>
#include <cmath>

namespace {
constexpr UINT TIMER_TOAST_ANIM = 301;
constexpr UINT TIMER_TOAST_AUTO = 302;

std::wstring formatHm(int64_t sec) {
    if (sec <= 0) return L"";
    std::time_t t = static_cast<std::time_t>(sec);
    std::tm tmVal{};
    localtime_s(&tmVal, &t);
    wchar_t buf[16]{};
    wcsftime(buf, 16, L"%H:%M", &tmVal);
    return buf;
}
} // namespace

ReminderToastWindow::ReminderToastWindow(std::wstring todoId, std::wstring text, int64_t epochSec,
                                         bool dark, int slotIndex, ReminderToastCallbacks cb, HWND anchorHwnd)
    : todoId_(std::move(todoId)),
      text_(std::move(text)),
      timeStr_(formatHm(epochSec)),
      dark_(dark),
      slotIndex_(slotIndex),
      anchorHwnd_(anchorHwnd),
      cb_(std::move(cb)) {}

ReminderToastWindow::~ReminderToastWindow() {
    destroy();
}

void ReminderToastWindow::destroy() {
    stopAnim();
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    surface_.destroy();
}

void ReminderToastWindow::ensureResources() {
    float scale = win_effects::getDpiScale(hwnd_);
    if (fontBody_ && std::fabs(scale - builtScale_) < 0.01f) return;
    builtScale_ = scale;
    fontTitle_ = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    fontBody_  = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 13.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    fontBtn_   = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
}

void ReminderToastWindow::setSlotIndex(int slotIndex) {
    if (slotIndex_ != slotIndex) {
        slotIndex_ = slotIndex;
        updateWindowPos();
    }
}

void ReminderToastWindow::updateWindowPos() {
    if (!hwnd_) return;
    HMONITOR hMon = MonitorFromWindow(anchorHwnd_ ? anchorHwnd_ : hwnd_, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT wa{};
    if (GetMonitorInfoW(hMon, &mi)) wa = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float scale = win_effects::getDpiScale(hwnd_);
    int w = static_cast<int>(CARD_W * scale);
    int h = static_cast<int>(CARD_H * scale);
    int margin = static_cast<int>(16 * scale);
    int gap = static_cast<int>(10 * scale);

    int targetX = wa.right - w - margin;
    int startX = wa.right + static_cast<int>(12 * scale);
    int x = static_cast<int>(std::lround(anim::lerp(static_cast<float>(startX), static_cast<float>(targetX), slide_.value)));
    int y = wa.bottom - margin - h - slotIndex_ * (h + gap);
    if (y < wa.top + margin) y = wa.top + margin;

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

bool ReminderToastWindow::create() {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ReminderToastWindow::WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"AuraNoteReminderToast";
        RegisterClassExW(&wc);
        registered = true;
    }

    HMONITOR hMon = MonitorFromWindow(anchorHwnd_ ? anchorHwnd_ : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT wa{};
    if (GetMonitorInfoW(hMon, &mi)) wa = mi.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int initW = static_cast<int>(CARD_W);
    int initH = static_cast<int>(CARD_H);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"AuraNoteReminderToast", L"AuraNote 提醒",
        WS_POPUP,
        wa.right, wa.bottom - initH - 16, initW, initH,
        nullptr, nullptr, GetModuleHandleW(nullptr), this);

    if (!hwnd_) return false;

    win_effects::disableWindowTransitions(hwnd_);
    win_effects::applyFrostedGlass(hwnd_, dark_);
    slide_.snap(0.0f);
    slide_.target = 1.0f;
    updateWindowPos();

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd_);
    sound::playReminderChime();
    startAnim();

    // Auto-dismiss after 45 seconds if user ignores it
    SetTimer(hwnd_, TIMER_TOAST_AUTO, 45000, nullptr);
    return true;
}

void ReminderToastWindow::refreshTheme(bool dark) {
    dark_ = dark;
    if (hwnd_) {
        win_effects::applyFrostedGlass(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ReminderToastWindow::startAnim() {
    if (!animRunning_ && hwnd_) {
        timeBeginPeriod(1);
        QueryPerformanceCounter(&lastTick_);
        SetTimer(hwnd_, TIMER_TOAST_ANIM, 8, nullptr);
        animRunning_ = true;
    }
}

void ReminderToastWindow::stopAnim() {
    if (animRunning_) {
        if (hwnd_) KillTimer(hwnd_, TIMER_TOAST_ANIM);
        timeEndPeriod(1);
        animRunning_ = false;
    }
}

void ReminderToastWindow::stepAnim(float dt) {
    bool moving = slide_.isActive();
    bool active = false;
    active |= slide_.step(dt);
    active |= hoverDone_.step(dt);
    active |= hoverSnooze_.step(dt);
    active |= hoverClose_.step(dt);

    if (moving || slide_.isActive()) {
        updateWindowPos();
    }
    if (closing_ && !slide_.isActive()) {
        stopAnim();
        HWND h = hwnd_;
        hwnd_ = nullptr;
        if (h) DestroyWindow(h);
        if (cb_.onClosed) cb_.onClosed(todoId_);
        return;
    }
    if (!moving && active) {
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
    if (!active) {
        stopAnim();
    }
}

ReminderToastWindow::HitZone ReminderToastWindow::hitTest(POINT pt) const {
    float scale = win_effects::getDpiScale(hwnd_);
    float x = pt.x / scale;
    float y = pt.y / scale;
    auto inR = [&](const gfx::RectF& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    };
    if (inR(closeRect_)) return HitZone::CloseBtn;
    if (inR(doneRect_)) return HitZone::DoneBtn;
    if (inR(snoozeRect_)) return HitZone::SnoozeBtn;
    return HitZone::None;
}

void ReminderToastWindow::render(HDC paintDc) {
    ensureResources();

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;
    if (!surface_.ensure(paintDc, cw, ch)) return;

    theme::Palette pal = theme::buildPalette(dark_, AccentColor::SkyBlue);
    float scale = win_effects::getDpiScale(hwnd_);
    float w = cw / scale;
    float h = ch / scale;

    Gdiplus::Bitmap bmp(cw, ch, cw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(surface_.bits));
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale, scale);

    g.Clear(pal.glassTint);
    Gdiplus::Pen borderPen(pal.glassBorder, 1.0f);
    gfx::drawRoundedRect(g, borderPen, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f);

    // Left accent alarm badge
    Gdiplus::SolidBrush badgeBg(gfx::scaleAlpha(pal.accent, 0.14f));
    gfx::fillRoundedRect(g, badgeBg, 14.0f, 14.0f, 34.0f, 34.0f, 10.0f);
    {
        Gdiplus::GraphicsState bst = g.Save();
        g.TranslateTransform(31.0f, 31.0f);
        g.ScaleTransform(1.45f, 1.45f);
        gfx::drawAlarmClock(g, 0.0f, 0.0f, pal.accent);
        g.Restore(bst);
    }

    // Header: "待办提醒 · HH:MM"
    Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    std::wstring hdr = L"待办提醒";
    if (!timeStr_.empty()) hdr += L" · " + timeStr_;
    if (fontTitle_) {
        Gdiplus::SolidBrush tb(pal.textPrimary);
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(hdr.c_str(), static_cast<INT>(hdr.size()), fontTitle_.get(),
                     Gdiplus::RectF(58.0f, 13.0f, w - 98.0f, 20.0f), &sf, &tb);
    }

    // Close X button
    closeRect_ = {w - 32.0f, 10.0f, w - 10.0f, 32.0f};
    if (hoverClose_.value > 0.01f) {
        Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, hoverClose_.value));
        gfx::fillRoundedRect(g, hb, closeRect_.left, closeRect_.top, 22.0f, 22.0f, 6.0f);
    }
    {
        Gdiplus::Pen cp(pal.textSecondary, 1.4f);
        float cx = w - 21.0f, cy = 21.0f;
        g.DrawLine(&cp, cx - 3.8f, cy - 3.8f, cx + 3.8f, cy + 3.8f);
        g.DrawLine(&cp, cx + 3.8f, cy - 3.8f, cx - 3.8f, cy + 3.8f);
    }

    // Todo body text (up to 2 lines)
    if (fontBody_) {
        Gdiplus::StringFormat sfBody(Gdiplus::StringFormat::GenericTypographic());
        sfBody.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::SolidBrush bb(pal.textPrimary);
        g.DrawString(text_.c_str(), static_cast<INT>(text_.size()), fontBody_.get(),
                     Gdiplus::RectF(58.0f, 35.0f, w - 74.0f, 40.0f), &sfBody, &bb);
    }

    // Action buttons at bottom right: "稍后10分钟" & "已完成"
    float btnH = 24.0f;
    float btnY = h - btnH - 10.0f;
    float doneW = 66.0f;
    float snoozeW = 92.0f;

    doneRect_ = {w - 14.0f - doneW, btnY, w - 14.0f, btnY + btnH};
    snoozeRect_ = {doneRect_.left - 8.0f - snoozeW, btnY, doneRect_.left - 8.0f, btnY + btnH};

    // Snooze button
    Gdiplus::SolidBrush snzBg(pal.segmentTrack);
    gfx::fillRoundedRect(g, snzBg, snoozeRect_.left, snoozeRect_.top, snoozeW, btnH, 7.0f);
    if (hoverSnooze_.value > 0.01f) {
        Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, hoverSnooze_.value));
        gfx::fillRoundedRect(g, hb, snoozeRect_.left, snoozeRect_.top, snoozeW, btnH, 7.0f);
    }

    // Done button
    Gdiplus::Color doneCol = pal.accent;
    if (hoverDone_.value > 0.01f) {
        doneCol = Gdiplus::Color(
            255,
            static_cast<BYTE>(std::min(255, static_cast<int>(doneCol.GetR() + 18 * hoverDone_.value))),
            static_cast<BYTE>(std::min(255, static_cast<int>(doneCol.GetG() + 18 * hoverDone_.value))),
            255);
    }
    Gdiplus::SolidBrush doneBg(doneCol);
    gfx::fillRoundedRect(g, doneBg, doneRect_.left, doneRect_.top, doneW, btnH, 7.0f);

    if (fontBtn_) {
        Gdiplus::StringFormat sfC(Gdiplus::StringFormat::GenericTypographic());
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::SolidBrush snzTxt(pal.textPrimary);
        g.DrawString(L"稍后10分钟", -1, fontBtn_.get(),
                     Gdiplus::RectF(snoozeRect_.left, snoozeRect_.top, snoozeW, btnH), &sfC, &snzTxt);

        Gdiplus::SolidBrush doneTxt(Gdiplus::Color(255, 255, 255, 255));
        g.DrawString(L"已完成", -1, fontBtn_.get(),
                     Gdiplus::RectF(doneRect_.left, doneRect_.top, doneW, btnH), &sfC, &doneTxt);
    }

    surface_.blitTo(paintDc);
}

LRESULT CALLBACK ReminderToastWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ReminderToastWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<ReminderToastWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ReminderToastWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMsg(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ReminderToastWindow::handleMsg(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) return 0;
            break;

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd_, &ps);
            render(hdc);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && hovered_ != HitZone::None) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            HitZone hz = hitTest(pt);
            if (hz != hovered_) {
                hovered_ = hz;
                hoverDone_.target = (hz == HitZone::DoneBtn) ? 1.0f : 0.0f;
                hoverSnooze_.target = (hz == HitZone::SnoozeBtn) ? 1.0f : 0.0f;
                hoverClose_.target = (hz == HitZone::CloseBtn) ? 1.0f : 0.0f;
                startAnim();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            hovered_ = HitZone::None;
            hoverDone_.target = 0.0f;
            hoverSnooze_.target = 0.0f;
            hoverClose_.target = 0.0f;
            startAnim();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            HitZone hz = hitTest(pt);
            if (hz == HitZone::DoneBtn) {
                if (cb_.onMarkDone) cb_.onMarkDone(todoId_);
                closing_ = true;
                slide_.target = 0.0f;
                startAnim();
                return 0;
            }
            if (hz == HitZone::SnoozeBtn) {
                if (cb_.onSnooze) cb_.onSnooze(todoId_, 600);
                closing_ = true;
                slide_.target = 0.0f;
                startAnim();
                return 0;
            }
            if (hz == HitZone::CloseBtn) {
                closing_ = true;
                slide_.target = 0.0f;
                startAnim();
                return 0;
            }
            return 0;
        }

        case WM_TIMER:
            if (wParam == TIMER_TOAST_ANIM) {
                LARGE_INTEGER now{}, freq{};
                QueryPerformanceCounter(&now);
                QueryPerformanceFrequency(&freq);
                float dt = static_cast<float>(now.QuadPart - lastTick_.QuadPart) / static_cast<float>(freq.QuadPart);
                lastTick_ = now;
                if (dt > 0.05f) dt = 0.05f;
                if (dt < 0.001f) dt = 0.001f;
                stepAnim(dt);
                return 0;
            }
            if (wParam == TIMER_TOAST_AUTO) {
                KillTimer(hwnd_, TIMER_TOAST_AUTO);
                closing_ = true;
                slide_.target = 0.0f;
                startAnim();
                return 0;
            }
            break;

        case WM_DESTROY:
            stopAnim();
            KillTimer(hwnd_, TIMER_TOAST_AUTO);
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}
