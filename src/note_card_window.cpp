#include "note_card_window.hpp"
#include "win_effects.hpp"
#include "storage.hpp"
#include <commctrl.h>
#include <mmsystem.h>
#include <windowsx.h>
#include <algorithm>

namespace {
constexpr UINT TIMER_CARD_ANIM = 1;
constexpr int IDC_CARD_EDIT = 2001;
constexpr float HEADER_H = 36.0f;

LRESULT CALLBACK CardEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    if (msg == WM_KEYDOWN && wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL) {
        short delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int lines = -(delta / 120) * 3;
        SendMessageW(hwnd, EM_LINESCROLL, 0, lines);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, CardEditSubclassProc, uIdSubclass);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}
}

NoteCardWindow::NoteCardWindow(std::wstring noteId, NoteCardCallbacks cb)
    : noteId_(std::move(noteId)), cb_(std::move(cb)) {
    QueryPerformanceCounter(&lastTick_);
}

NoteCardWindow::~NoteCardWindow() {
    destroy();
}

bool NoteCardWindow::create() {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"AuraNoteMiniCard";
        RegisterClassExW(&wc);
        registered = true;
    }

    NoteItem* note = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
    RECT r = note ? note->tornRect : RECT{460, 140, 760, 420};
    int w = std::max<int>(240, r.right - r.left);
    int h = std::max<int>(180, r.bottom - r.top);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"AuraNoteMiniCard", L"AuraNote Card",
        WS_POPUP | WS_CLIPCHILDREN,
        r.left, r.top, w, h,
        nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) return false;

    hEdit_ = CreateWindowExW(
        0, L"EDIT", note ? note->content.c_str() : L"",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
        0, 0, 100, 100,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CARD_EDIT)),
        GetModuleHandleW(nullptr), nullptr);
    if (hEdit_) {
        win_effects::attachOpaqueEditSubclass(hEdit_);
        SetWindowSubclass(hEdit_, CardEditSubclassProc, 1, 0);
    }

    hTooltip_ = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (hTooltip_) {
        SendMessageW(hTooltip_, TTM_SETDELAYTIME, TTDT_INITIAL, 220);
        SendMessageW(hTooltip_, TTM_SETDELAYTIME, TTDT_AUTOPOP, 5000);
        SendMessageW(hTooltip_, TTM_SETDELAYTIME, TTDT_RESHOW, 80);
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = hwnd_;
        ti.uId = reinterpret_cast<UINT_PTR>(hwnd_);
        ti.lpszText = const_cast<LPWSTR>(L"");
        SendMessageW(hTooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }

    refreshTheme();
    layoutChildren();

    if (note) {
        win_effects::applyZOrderMode(hwnd_, note->tornZOrder);
    }
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    return true;
}

void NoteCardWindow::destroy() {
    stopAnimTimer();
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    discardResources();
    if (hEditBrush_) { DeleteObject(hEditBrush_); hEditBrush_ = nullptr; }
    if (hFont_) { DeleteObject(hFont_); hFont_ = nullptr; }
}

void NoteCardWindow::refreshTheme() {
    if (!hwnd_) return;
    bool dark = cb_.isDark ? cb_.isDark() : false;
    win_effects::applyFrostedGlass(hwnd_, dark);
    updateEditColors();

    float scale = win_effects::getDpiScale(hwnd_);
    if (hFont_) DeleteObject(hFont_);
    hFont_ = CreateFontW(-static_cast<int>(14 * scale), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                         CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    if (hEdit_) SendMessageW(hEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(hFont_), TRUE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void NoteCardWindow::updateEditColors() {
    bool dark = cb_.isDark ? cb_.isDark() : false;
    NoteItem* note = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
    AccentColor ac = note ? note->accent : AccentColor::WarmYellow;

    if (!dark) {
        switch (ac) {
            case AccentColor::WarmYellow: editBgRgb_ = RGB(255, 251, 236); break;
            case AccentColor::SkyBlue:    editBgRgb_ = RGB(244, 249, 255); break;
            case AccentColor::MintGreen:  editBgRgb_ = RGB(244, 253, 247); break;
            case AccentColor::RosePink:   editBgRgb_ = RGB(255, 246, 249); break;
            default:                      editBgRgb_ = RGB(255, 255, 255); break;
        }
        editTextRgb_ = RGB(28, 28, 30);
    } else {
        switch (ac) {
            case AccentColor::WarmYellow: editBgRgb_ = RGB(52, 48, 36); break;
            case AccentColor::SkyBlue:    editBgRgb_ = RGB(36, 46, 60); break;
            case AccentColor::MintGreen:  editBgRgb_ = RGB(34, 52, 42); break;
            case AccentColor::RosePink:   editBgRgb_ = RGB(56, 38, 44); break;
            default:                      editBgRgb_ = RGB(42, 43, 49); break;
        }
        editTextRgb_ = RGB(242, 242, 247);
    }

    if (hEditBrush_) DeleteObject(hEditBrush_);
    hEditBrush_ = CreateSolidBrush(editBgRgb_);
    if (hEdit_) InvalidateRect(hEdit_, nullptr, TRUE);
}

void NoteCardWindow::syncTextFromModel() {
    if (!hEdit_) return;
    NoteItem* note = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
    if (!note) return;
    int len = GetWindowTextLengthW(hEdit_);
    std::wstring cur(len + 1, L'\0');
    GetWindowTextW(hEdit_, &cur[0], len + 1);
    cur.resize(len);
    if (cur != note->content) {
        suppressEditNotify_ = true;
        SetWindowTextW(hEdit_, note->content.c_str());
        suppressEditNotify_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void NoteCardWindow::ensureResources() {
    if (!titleFont_) {
        titleFont_ = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    }
}

void NoteCardWindow::discardResources() {
    surface_.destroy();
    titleFont_.reset();
}

void NoteCardWindow::layoutChildren() {
    if (!hwnd_ || !hEdit_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = win_effects::getDpiScale(hwnd_);
    int padX = static_cast<int>(14 * scale);
    int topY = static_cast<int>((HEADER_H + 8) * scale);
    int padBot = static_cast<int>(14 * scale);
    int w = std::max<int>(40, (rc.right - rc.left) - padX * 2);
    int h = std::max<int>(40, (rc.bottom - rc.top) - topY - padBot);
    MoveWindow(hEdit_, padX, topY, w, h, TRUE);
}

NoteCardWindow::HitZone NoteCardWindow::hitTestHeader(POINT pt) const {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = win_effects::getDpiScale(hwnd_);
    float x = pt.x / scale;
    float y = pt.y / scale;
    float w = (rc.right - rc.left) / scale;
    if (y < 0 || y > HEADER_H) return HitZone::None;

    if (x >= 10 && x <= 30) return HitZone::ColorDot;
    if (x >= w - 34 && x <= w - 10) return HitZone::CloseBtn;
    if (x >= w - 62 && x <= w - 36) return HitZone::PinBtn;
    return HitZone::DragHeader;
}

void NoteCardWindow::startAnimTimer() {
    if (!animTimerRunning_ && hwnd_) {
        timeBeginPeriod(1);
        QueryPerformanceCounter(&lastTick_);
        SetTimer(hwnd_, TIMER_CARD_ANIM, 8, nullptr);
        animTimerRunning_ = true;
    }
}

void NoteCardWindow::stopAnimTimer() {
    if (animTimerRunning_) {
        if (hwnd_) KillTimer(hwnd_, TIMER_CARD_ANIM);
        timeEndPeriod(1);
        animTimerRunning_ = false;
    }
}

void NoteCardWindow::stepAnimations(float dt) {
    bool active = false;
    active |= hoverDot_.step(dt);
    active |= hoverPin_.step(dt);
    active |= hoverClose_.step(dt);
    if (active) {
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    } else {
        stopAnimTimer();
    }
}

void NoteCardWindow::updateTooltip(HitZone hz) {
    if (!hTooltip_) return;
    std::wstring tip;
    if (hz == HitZone::ColorDot) {
        tip = L"切换便签配色";
    } else if (hz == HitZone::PinBtn) {
        NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
        bool pinned = (n && n->tornZOrder == ZOrderMode::AlwaysOnTop);
        tip = pinned ? L"已置顶" : L"未置顶";
    } else if (hz == HitZone::CloseBtn) {
        tip = L"收回至主面板";
    }
    if (tip != lastTooltipText_) {
        lastTooltipText_ = tip;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = hwnd_;
        ti.uId = reinterpret_cast<UINT_PTR>(hwnd_);
        ti.lpszText = const_cast<LPWSTR>(lastTooltipText_.c_str());
        SendMessageW(hTooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        if (lastTooltipText_.empty()) SendMessageW(hTooltip_, TTM_POP, 0, 0);
    }
}

void NoteCardWindow::render(HDC paintDc) {
    ensureResources();

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;
    if (!surface_.ensure(paintDc, cw, ch)) return;

    NoteItem* note = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
    bool dark = cb_.isDark ? cb_.isDark() : false;
    AccentColor ac = note ? note->accent : AccentColor::WarmYellow;
    theme::Palette pal = theme::buildPalette(dark, ac);

    float scale = win_effects::getDpiScale(hwnd_);
    float w = cw / scale;
    float h = ch / scale;

    Gdiplus::Bitmap bmp(cw, ch, cw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(surface_.bits));
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale, scale);

    g.Clear(theme::cardTintFor(ac, dark));

    // Subtle Apple 1px hairline border matching 8px rounded corners
    Gdiplus::Pen borderPen(pal.glassBorder, 1.0f);
    gfx::drawRoundedRect(g, borderPen, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f);

    // Elevated inner editor card
    Gdiplus::Color cardFill(255, GetRValue(editBgRgb_), GetGValue(editBgRgb_), GetBValue(editBgRgb_));
    Gdiplus::SolidBrush cardBr(cardFill);
    gfx::fillRoundedRect(g, cardBr, 8.0f, HEADER_H + 2.0f, w - 16.0f, h - HEADER_H - 10.0f, 10.0f);

    // Header: Accent color dot
    float dotScale = 1.0f + hoverDot_.value * 0.18f;
    if (hoverDot_.value > 0.01f) {
        Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, hoverDot_.value));
        g.FillEllipse(&hb, 10.0f, HEADER_H * 0.5f - 10.0f, 20.0f, 20.0f);
    }
    Gdiplus::SolidBrush dotBr(theme::accentColorFor(ac, dark));
    float dr = 5.5f * dotScale;
    g.FillEllipse(&dotBr, 20.0f - dr, HEADER_H * 0.5f - dr, dr * 2.0f, dr * 2.0f);

    // Title
    std::wstring title = (note && !note->title.empty()) ? note->title : L"笔记";
    if (titleFont_) {
        Gdiplus::SolidBrush tb(pal.textPrimary);
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::RectF tr(34.0f, 0.0f, std::max(20.0f, w - 102.0f), HEADER_H);
        g.DrawString(title.c_str(), static_cast<INT>(title.size()), titleFont_.get(), tr, &sf, &tb);
    }

    // Pin button
    bool isTopPinned = (note && note->tornZOrder == ZOrderMode::AlwaysOnTop);
    if (isTopPinned) {
        Gdiplus::SolidBrush actBg(gfx::scaleAlpha(pal.accent, 0.14f));
        gfx::fillRoundedRect(g, actBg, w - 61.0f, 6.0f, 24.0f, 24.0f, 6.0f);
    }
    if (hoverPin_.value > 0.01f) {
        Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, hoverPin_.value));
        gfx::fillRoundedRect(g, hb, w - 61.0f, 6.0f, 24.0f, 24.0f, 6.0f);
    }
    Gdiplus::Color pinCol = isTopPinned ? pal.accent : pal.textSecondary;
    gfx::drawPushpin(g, w - 49.0f, 18.0f, pinCol, isTopPinned);

    // Close / Dock back button
    if (hoverClose_.value > 0.01f) {
        Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, hoverClose_.value));
        gfx::fillRoundedRect(g, hb, w - 33.0f, 6.0f, 24.0f, 24.0f, 6.0f);
    }
    Gdiplus::Pen clsPen(pal.textSecondary, 1.5f);
    float cx = w - 21.0f, cy = 18.0f;
    g.DrawLine(&clsPen, cx - 4.0f, cy - 4.0f, cx + 4.0f, cy + 4.0f);
    g.DrawLine(&clsPen, cx + 4.0f, cy - 4.0f, cx - 4.0f, cy + 4.0f);

    surface_.blitTo(paintDc);
}

LRESULT CALLBACK NoteCardWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    NoteCardWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<NoteCardWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<NoteCardWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMsg(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT NoteCardWindow::handleMsg(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) return 0;
            break;

        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            float scale = win_effects::getDpiScale(hwnd_);
            int border = static_cast<int>(6 * scale);
            bool left   = pt.x < rc.left + border;
            bool right  = pt.x >= rc.right - border;
            bool top    = pt.y < rc.top + border;
            bool bottom = pt.y >= rc.bottom - border;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            return HTCLIENT;
        }

        case WM_SIZE:
            layoutChildren();
            InvalidateRect(hwnd_, nullptr, FALSE);
            if (NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr) {
                GetWindowRect(hwnd_, &n->tornRect);
                if (cb_.onChanged) cb_.onChanged(noteId_);
            }
            return 0;

        case WM_EXITSIZEMOVE:
            if (NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr) {
                GetWindowRect(hwnd_, &n->tornRect);
                if (cb_.onChanged) cb_.onChanged(noteId_);
            }
            return 0;

        case WM_WINDOWPOSCHANGING:
            if (NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr) {
                win_effects::handleWindowPosChanging(hwnd_, reinterpret_cast<WINDOWPOS*>(lParam), n->tornZOrder);
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd_, &ps);
            render(hdc);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lParam) == hEdit_) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, editTextRgb_);
                SetBkColor(hdc, editBgRgb_);
                return reinterpret_cast<LRESULT>(hEditBrush_);
            }
            break;

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            HitZone hz = hitTestHeader(pt);
            if (hz != hovered_) {
                hovered_ = hz;
                hoverDot_.target   = (hz == HitZone::ColorDot) ? 1.0f : 0.0f;
                hoverPin_.target   = (hz == HitZone::PinBtn) ? 1.0f : 0.0f;
                hoverClose_.target = (hz == HitZone::CloseBtn) ? 1.0f : 0.0f;
                updateTooltip(hz);
                startAnimTimer();
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            hovered_ = HitZone::None;
            hoverDot_.target = hoverPin_.target = hoverClose_.target = 0.0f;
            updateTooltip(HitZone::None);
            startAnimTimer();
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            HitZone hz = hitTestHeader(pt);
            if (hz == HitZone::DragHeader) {
                ReleaseCapture();
                SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr;
            if (!n) return 0;

            if (hz == HitZone::ColorDot) {
                int next = (static_cast<int>(n->accent) + 1) % 5;
                n->accent = static_cast<AccentColor>(next);
                updateEditColors();
                InvalidateRect(hwnd_, nullptr, FALSE);
                if (cb_.onChanged) cb_.onChanged(noteId_);
            } else if (hz == HitZone::PinBtn) {
                n->tornZOrder = (n->tornZOrder == ZOrderMode::AlwaysOnTop)
                    ? ZOrderMode::DesktopPinned
                    : ZOrderMode::AlwaysOnTop;
                win_effects::applyZOrderMode(hwnd_, n->tornZOrder);
                InvalidateRect(hwnd_, nullptr, FALSE);
                if (cb_.onChanged) cb_.onChanged(noteId_);
            } else if (hz == HitZone::CloseBtn) {
                n->tornOut = false;
                if (cb_.onClosed) cb_.onClosed(noteId_);
                DestroyWindow(hwnd_);
            }
            return 0;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_CARD_EDIT && HIWORD(wParam) == EN_CHANGE && !suppressEditNotify_) {
                if (NoteItem* n = cb_.getNote ? cb_.getNote(noteId_) : nullptr) {
                    int len = GetWindowTextLengthW(hEdit_);
                    std::wstring text(len + 1, L'\0');
                    GetWindowTextW(hEdit_, &text[0], len + 1);
                    text.resize(len);
                    n->content = std::move(text);
                    n->updatedAt = storage::nowEpochSec();

                    std::wstring title = L"无标题笔记";
                    size_t pos = 0;
                    while (pos < n->content.size() && (n->content[pos] == L'\r' || n->content[pos] == L'\n' || n->content[pos] == L' ')) ++pos;
                    if (pos < n->content.size()) {
                        size_t end = n->content.find_first_of(L"\r\n", pos);
                        title = (end == std::wstring::npos) ? n->content.substr(pos) : n->content.substr(pos, end - pos);
                        if (title.size() > 30) title.resize(30);
                    }
                    n->title = title;
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    if (cb_.onChanged) cb_.onChanged(noteId_);
                }
            }
            break;

        case WM_TIMER:
            if (wParam == TIMER_CARD_ANIM) {
                LARGE_INTEGER now{}, freq{};
                QueryPerformanceCounter(&now);
                QueryPerformanceFrequency(&freq);
                float dt = static_cast<float>(now.QuadPart - lastTick_.QuadPart) / static_cast<float>(freq.QuadPart);
                lastTick_ = now;
                if (dt > 0.05f) dt = 0.05f;
                if (dt < 0.001f) dt = 0.001f;
                stepAnimations(dt);
                return 0;
            }
            break;

        case WM_DPICHANGED:
            refreshTheme();
            layoutChildren();
            return 0;

        case WM_DESTROY:
            stopAnimTimer();
            discardResources();
            hwnd_ = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}
