#include "main_window.hpp"
#include "storage.hpp"
#include "win_effects.hpp"
#include "reminder_dialog.hpp"
#include "sound.hpp"
#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace {

constexpr UINT TIMER_ANIM       = 101;
constexpr UINT TIMER_SAVE       = 102;
constexpr UINT TIMER_REMINDER   = 103;
constexpr UINT TIMER_DOCK_CHECK = 104;
constexpr UINT TIMER_PILL_HOVER = 201;

constexpr int IDC_QUICK_INPUT = 3001;
constexpr int IDC_INLINE_EDIT = 3002;
constexpr int IDC_NOTE_EDIT   = 3003;

constexpr float HEADER_H         = 46.0f;
constexpr float PAD_X            = 14.0f;
constexpr float DOCK_PILL_HIT_W  = 7.0f;
constexpr float DOCK_PILL_HIT_H  = 98.0f;
constexpr UINT  DOCK_HOVER_DELAY_MS = 120;
constexpr int   DOCK_EXPAND_MARGIN_PX = 18;

std::wstring formatShortTime(int64_t epochSec) {
    if (epochSec <= 0) return L"";
    std::time_t t = static_cast<std::time_t>(epochSec);
    std::tm tmVal{};
    localtime_s(&tmVal, &t);
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%02d/%02d %02d:%02d",
                  tmVal.tm_mon + 1, tmVal.tm_mday, tmVal.tm_hour, tmVal.tm_min);
    return buf;
}

std::wstring firstNonEmptyLine(const std::wstring& s, const std::wstring& fallback) {
    size_t pos = 0;
    while (pos < s.size() && (s[pos] == L'\r' || s[pos] == L'\n' || s[pos] == L' ')) ++pos;
    if (pos >= s.size()) return fallback;
    size_t end = s.find_first_of(L"\r\n", pos);
    std::wstring line = (end == std::wstring::npos) ? s.substr(pos) : s.substr(pos, end - pos);
    if (line.size() > 16) {
        line.resize(15);
        line += L"…";
    }
    return line;
}

} // namespace

MainWindow::MainWindow() {
    QueryPerformanceCounter(&lastTick_);
}

MainWindow::~MainWindow() {
    stopAnimTimer();
    if (hwnd_) {
        KillTimer(hwnd_, TIMER_SAVE);
        KillTimer(hwnd_, TIMER_REMINDER);
        KillTimer(hwnd_, TIMER_DOCK_CHECK);
    }

    tornCards_.clear();
    reminderToasts_.clear();
    if (hDockPill_) {
        DestroyWindow(hDockPill_);
        hDockPill_ = nullptr;
    }
    tray_.destroy();
    discardResources();

    if (hCardBrush_) { DeleteObject(hCardBrush_); hCardBrush_ = nullptr; }
    if (hFontRegular_) { DeleteObject(hFontRegular_); hFontRegular_ = nullptr; }
    if (hFontSmall_) { DeleteObject(hFontSmall_); hFontSmall_ = nullptr; }
}

bool MainWindow::init(bool startedWithAutostart) {
    storage::loadData(data_);
    isDark_ = win_effects::resolveIsDark(data_.config.theme);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"AuraNoteMainWindow";
    RegisterClassExW(&wc);

    msgTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

    RECT r = data_.config.mainRect;
    int w = std::max<int>(290, r.right - r.left);
    int h = std::max<int>(320, r.bottom - r.top);

    if (data_.config.dockSide == DockSide::None) {
        HMONITOR hMon = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi)) {
            RECT wa = mi.rcWork;
            int maxW = std::max<int>(290, wa.right - wa.left);
            int maxH = std::max<int>(320, wa.bottom - wa.top);
            w = std::min(w, maxW);
            h = std::min(h, maxH);
            r.left = std::clamp<LONG>(r.left, wa.left, std::max<LONG>(wa.left, wa.right - w));
            r.top  = std::clamp<LONG>(r.top,  wa.top,  std::max<LONG>(wa.top,  wa.bottom - h));
            r.right = r.left + w;
            r.bottom = r.top + h;
            data_.config.mainRect = r;
        }
    }

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"AuraNoteMainWindow", L"AuraNote",
        WS_POPUP | WS_CLIPCHILDREN,
        r.left, r.top, w, h,
        nullptr, nullptr, GetModuleHandleW(nullptr), this);

    if (!hwnd_) return false;

    win_effects::disableWindowTransitions(hwnd_);
    createDockPillWindow();
    createChildControls();
    refreshTheme(true);
    updateTabTarget();
    tabThumbX_.snap(tabThumbX_.target);
    tabThumbW_.snap(tabThumbW_.target);
    recomputeTodoLayout(true);
    syncNoteEditorFromModel();

    if (data_.config.dockSide != DockSide::None) {
        dockExpanded_ = false;
        dockSlide_.snap(0.0f);
        applyDockPositionImmediate();
        win_effects::applyZOrderMode(hwnd_, data_.config.zOrder);
        layoutControls();
        ShowWindow(hwnd_, SW_HIDE);
        showDockPill();
    } else {
        dockExpanded_ = true;
        dockSlide_.snap(1.0f);
        win_effects::applyZOrderMode(hwnd_, data_.config.zOrder);
        layoutControls();
        ShowWindow(hwnd_, startedWithAutostart ? SW_SHOWNOACTIVATE : SW_SHOW);
        UpdateWindow(hwnd_);
    }

    tray_.create(hwnd_, L"AuraNote - 极简桌面便签与待办");
    SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(tray_.icon()));

    for (auto& note : data_.notes) {
        if (note.tornOut) {
            NoteCardCallbacks cb;
            cb.getNote = [this](const std::wstring& id) -> NoteItem* {
                for (auto& n : data_.notes) if (n.id == id) return &n;
                return nullptr;
            };
            cb.onChanged = [this](const std::wstring& id) {
                if (activeNote() && activeNote()->id == id) syncNoteEditorFromModel();
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
            };
            cb.onClosed = [this](const std::wstring& id) {
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                PostMessageW(hwnd_, WM_APP + 50, 0, 0);
            };
            cb.isDark = [this]() { return isDark_; };
            auto card = std::make_unique<NoteCardWindow>(note.id, std::move(cb));
            if (card->create()) {
                tornCards_.push_back(std::move(card));
            }
        }
    }

    SetTimer(hwnd_, TIMER_REMINDER, 10000, nullptr);
    return true;
}

int MainWindow::runMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void MainWindow::createChildControls() {
    hQuickInput_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 100, 24,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_QUICK_INPUT)),
        GetModuleHandleW(nullptr), nullptr);
    SendMessageW(hQuickInput_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L"添加待办事项，回车确认..."));
    win_effects::attachOpaqueEditSubclass(hQuickInput_);
    SetWindowSubclass(hQuickInput_, QuickEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    hInlineEdit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
        0, 0, 100, 24,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_INLINE_EDIT)),
        GetModuleHandleW(nullptr), nullptr);
    win_effects::attachOpaqueEditSubclass(hInlineEdit_);
    SetWindowSubclass(hInlineEdit_, InlineEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

    hNoteEdit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
        0, 0, 100, 100,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_NOTE_EDIT)),
        GetModuleHandleW(nullptr), nullptr);
    win_effects::attachOpaqueEditSubclass(hNoteEdit_);
    SetWindowSubclass(hNoteEdit_, NoteEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));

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
}

void MainWindow::ensureResources() {
    if (!fontTitle_) {
        fontTitle_ = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        fontBody_  = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 13.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        fontSmall_ = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        fontTiny_  = std::make_unique<Gdiplus::Font>(L"Microsoft YaHei UI", 10.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        // Compute exact typographic single-line height for Chinese alignment
        HDC dc = GetDC(hwnd_);
        if (dc) {
            Gdiplus::Graphics g(dc);
            Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
            Gdiplus::RectF box{};
            g.MeasureString(L"中文测试Ag", 6, fontBody_.get(), Gdiplus::PointF(0, 0), &sf, &box);
            if (box.Height > 10.0f) singleLineH_ = box.Height;
            ReleaseDC(hwnd_, dc);
        }
    }
}

void MainWindow::discardResources() {
    surface_.destroy();
    fontTitle_.reset();
    fontBody_.reset();
    fontSmall_.reset();
    fontTiny_.reset();
}

float MainWindow::measureTextHeight(const std::wstring& txt, float maxW, float* outLineW) {
    ensureResources();
    float h = singleLineH_;
    if (outLineW) *outLineW = 0.0f;
    if (!fontBody_ || txt.empty()) return h;

    HDC dc = GetDC(hwnd_);
    if (dc) {
        Gdiplus::Graphics g(dc);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        Gdiplus::RectF layout(0.0f, 0.0f, std::max(40.0f, maxW), 800.0f);
        Gdiplus::RectF bound{};
        g.MeasureString(txt.c_str(), static_cast<INT>(txt.size()), fontBody_.get(), layout, &sf, &bound);
        h = std::max(singleLineH_, bound.Height);
        if (outLineW) *outLineW = std::min(maxW, bound.Width);
        ReleaseDC(hwnd_, dc);
    }
    return h;
}

void MainWindow::updateEditBrushes() {
    theme::Palette pal = theme::buildPalette(isDark_);
    cardBgRgb_ = pal.cardBgRgb;
    cardTextRgb_ = pal.textRgb;
    if (hCardBrush_) DeleteObject(hCardBrush_);
    hCardBrush_ = CreateSolidBrush(cardBgRgb_);
    if (hQuickInput_) InvalidateRect(hQuickInput_, nullptr, TRUE);
    if (hInlineEdit_) InvalidateRect(hInlineEdit_, nullptr, TRUE);
    if (hNoteEdit_) InvalidateRect(hNoteEdit_, nullptr, TRUE);
}

void MainWindow::refreshTheme(bool force) {
    bool newDark = win_effects::resolveIsDark(data_.config.theme);
    if (force || newDark != isDark_) {
        isDark_ = newDark;
        win_effects::applyFrostedGlass(hwnd_, isDark_);
        updateEditBrushes();
        for (auto& c : tornCards_) {
            if (c) c->refreshTheme();
        }
        for (auto& rt : reminderToasts_) {
            if (rt) rt->refreshTheme(isDark_);
        }
        if (hDockPill_ && IsWindowVisible(hDockPill_)) {
            updateDockPillVisual();
        }
    }

    float scale = win_effects::getDpiScale(hwnd_);
    if (hFontRegular_) DeleteObject(hFontRegular_);
    if (hFontSmall_) DeleteObject(hFontSmall_);
    hFontRegular_ = CreateFontW(-static_cast<int>(14 * scale), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    hFontSmall_ = CreateFontW(-static_cast<int>(13 * scale), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    if (hQuickInput_) SendMessageW(hQuickInput_, WM_SETFONT, reinterpret_cast<WPARAM>(hFontRegular_), TRUE);
    if (hInlineEdit_) SendMessageW(hInlineEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(hFontSmall_), TRUE);
    if (hNoteEdit_) SendMessageW(hNoteEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(hFontRegular_), TRUE);

    InvalidateRect(hwnd_, nullptr, FALSE);
}

GroupTab* MainWindow::activeGroup() {
    for (auto& g : data_.groups) {
        if (g.id == data_.config.activeGroupId) return &g;
    }
    return data_.groups.empty() ? nullptr : &data_.groups[0];
}

const GroupTab* MainWindow::activeGroup() const {
    for (const auto& g : data_.groups) {
        if (g.id == data_.config.activeGroupId) return &g;
    }
    return data_.groups.empty() ? nullptr : &data_.groups[0];
}

TabKind MainWindow::activeTabKind() const {
    const GroupTab* g = activeGroup();
    return g ? g->kind : TabKind::Todo;
}

NoteItem* MainWindow::activeNote() {
    const GroupTab* g = activeGroup();
    std::wstring gid = g ? g->id : L"notes";
    for (auto& n : data_.notes) {
        if (n.id == data_.config.activeNoteId && n.groupId == gid) return &n;
    }
    NoteItem* bestNonEmpty = nullptr;
    NoteItem* bestAny = nullptr;
    for (auto& n : data_.notes) {
        if (n.groupId != gid) continue;
        if (!bestAny || n.updatedAt > bestAny->updatedAt) bestAny = &n;
        bool hasContent = n.content.find_first_not_of(L" \t\r\n") != std::wstring::npos;
        if (hasContent && (!bestNonEmpty || n.updatedAt > bestNonEmpty->updatedAt)) {
            bestNonEmpty = &n;
        }
    }
    NoteItem* chosen = bestNonEmpty ? bestNonEmpty : bestAny;
    if (chosen) data_.config.activeNoteId = chosen->id;
    return chosen;
}

void MainWindow::layoutControls() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = win_effects::getDpiScale(hwnd_);
    float w = (rc.right - rc.left) / scale;
    float h = (rc.bottom - rc.top) / scale;

    bool showContents = (data_.config.dockSide == DockSide::None) || dockExpanded_ || dockSlide_.value > 0.05f;
    TabKind kind = activeTabKind();

    if (!showContents) {
        ShowWindow(hQuickInput_, SW_HIDE);
        ShowWindow(hInlineEdit_, SW_HIDE);
        ShowWindow(hNoteEdit_, SW_HIDE);
        return;
    }

    if (kind == TabKind::Todo) {
        ShowWindow(hNoteEdit_, SW_HIDE);
        ShowWindow(hQuickInput_, SW_SHOW);
        int qx = static_cast<int>((PAD_X + 28.0f) * scale);
        int qy = static_cast<int>((HEADER_H + 15.0f) * scale);
        int qw = std::max<int>(60, static_cast<int>((w - PAD_X * 2 - 40.0f) * scale));
        int qh = static_cast<int>(22.0f * scale);
        MoveWindow(hQuickInput_, qx, qy, qw, qh, TRUE);

        if (!editingTodoId_.empty()) {
            ShowWindow(hInlineEdit_, SW_SHOW);
            MoveWindow(hInlineEdit_,
                       static_cast<int>(editingTodoRect_.left * scale),
                       static_cast<int>(editingTodoRect_.top * scale),
                       std::max<int>(40, static_cast<int>((editingTodoRect_.right - editingTodoRect_.left) * scale)),
                       std::max<int>(20, static_cast<int>((editingTodoRect_.bottom - editingTodoRect_.top) * scale)),
                       TRUE);
        } else {
            ShowWindow(hInlineEdit_, SW_HIDE);
        }
    } else {
        ShowWindow(hQuickInput_, SW_HIDE);
        ShowWindow(hInlineEdit_, SW_HIDE);
        NoteItem* note = activeNote();
        if (note) {
            ShowWindow(hNoteEdit_, SW_SHOW);
            int nx = static_cast<int>((PAD_X + 12.0f) * scale);
            int ny = static_cast<int>((HEADER_H + 54.0f) * scale);
            int nw = std::max<int>(60, static_cast<int>((w - PAD_X * 2 - 24.0f) * scale));
            int nh = std::max<int>(60, static_cast<int>((h - HEADER_H - 96.0f) * scale));
            MoveWindow(hNoteEdit_, nx, ny, nw, nh, TRUE);
        } else {
            ShowWindow(hNoteEdit_, SW_HIDE);
        }
    }
}

void MainWindow::updateTabTarget() {
    float x = PAD_X + 3.0f;
    for (size_t i = 0; i < data_.groups.size() && i < 3; ++i) {
        float btnW = 72.0f;
        if (data_.groups[i].id == data_.config.activeGroupId) {
            tabThumbX_.target = x;
            tabThumbW_.target = btnW;
            return;
        }
        x += btnW + 2.0f;
    }
}

void MainWindow::recomputeTodoLayout(bool snap) {
    todoRows_.clear();
    if (activeTabKind() != TabKind::Todo) return;

    ensureResources();
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    float scale = win_effects::getDpiScale(hwnd_);
    float w = (rc.right - rc.left) / scale;
    float textW = std::max(80.0f, w - PAD_X * 2 - 116.0f);

    std::wstring gid = activeGroup() ? activeGroup()->id : L"todos";

    std::vector<const TodoItem*> activeItems;
    std::vector<const TodoItem*> doneItems;
    for (const auto& t : data_.todos) {
        if (t.groupId != gid) continue;
        if (t.done) doneItems.push_back(&t);
        else activeItems.push_back(&t);
    }

    std::sort(activeItems.begin(), activeItems.end(), [](const TodoItem* a, const TodoItem* b) {
        if (a->pinned != b->pinned) return a->pinned > b->pinned;
        return a->createdAt > b->createdAt;
    });
    std::sort(doneItems.begin(), doneItems.end(), [](const TodoItem* a, const TodoItem* b) {
        return a->updatedAt > b->updatedAt;
    });

    auto measureRow = [&](const TodoItem* t, float& outTextH) -> float {
        outTextH = measureTextHeight(t->text, textW);
        bool hasMeta = (t->pinned || (t->hasReminder && !t->done));
        if (hasMeta) {
            return std::max(54.0f, outTextH + 34.0f);
        }
        return std::max(42.0f, outTextH + 20.0f);
    };

    float curY = 0.0f;
    for (const auto* t : activeItems) {
        float th = singleLineH_;
        float rh = measureRow(t, th);
        auto& vis = todoVis_[t->id];
        vis.textH = th;
        vis.check.target = 0.0f;
        if (!vis.initialized || snap) {
            vis.y.snap(curY);
            vis.height.snap(rh);
            vis.check.snap(0.0f);
            vis.initialized = true;
        } else {
            vis.y.target = curY;
            vis.height.target = rh;
        }
        todoRows_.push_back({t->id, curY, rh, false, 0});
        curY += rh + 6.0f;
    }

    if (!doneItems.empty()) {
        todoRows_.push_back({L"__completed_hdr__", curY, 30.0f, true, static_cast<int>(doneItems.size())});
        curY += 34.0f;

        if (!data_.config.completedCollapsed) {
            for (const auto* t : doneItems) {
                float th = singleLineH_;
                float rh = measureRow(t, th);
                auto& vis = todoVis_[t->id];
                vis.textH = th;
                vis.check.target = 1.0f;
                if (!vis.initialized || snap) {
                    vis.y.snap(curY);
                    vis.height.snap(rh);
                    vis.check.snap(1.0f);
                    vis.initialized = true;
                } else {
                    vis.y.target = curY;
                    vis.height.target = rh;
                }
                todoRows_.push_back({t->id, curY, rh, false, 0});
                curY += rh + 6.0f;
            }
        }
    }

    float viewH = std::max(100.0f, ((rc.bottom - rc.top) / scale) - (HEADER_H + 68.0f));
    maxScroll_ = std::max(0.0f, curY - viewH + 10.0f);
    if (scrollOffset_.target > maxScroll_) scrollOffset_.target = maxScroll_;
    if (snap) scrollOffset_.snap(scrollOffset_.target);
    startAnimTimer();
}

void MainWindow::startAnimTimer() {
    if (!animTimerRunning_ && hwnd_) {
        timeBeginPeriod(1);
        QueryPerformanceCounter(&lastTick_);
        SetTimer(hwnd_, TIMER_ANIM, 8, nullptr);
        animTimerRunning_ = true;
    }
}

void MainWindow::stopAnimTimer() {
    if (animTimerRunning_) {
        if (hwnd_) KillTimer(hwnd_, TIMER_ANIM);
        timeEndPeriod(1);
        animTimerRunning_ = false;
    }
}

void MainWindow::stepAnimations(float dt) {
    bool otherActive = false;
    otherActive |= tabThumbX_.step(dt);
    otherActive |= tabThumbW_.step(dt);
    otherActive |= scrollOffset_.step(dt);

    for (auto& kv : todoVis_) {
        otherActive |= kv.second.y.step(dt);
        otherActive |= kv.second.height.step(dt);
        otherActive |= kv.second.check.step(dt);
        otherActive |= kv.second.hover.step(dt);
    }

    bool dockWasMoving = dockSlide_.isActive();
    bool dockStillActive = dockSlide_.step(dt);
    if (dockStillActive && std::fabs(dockSlide_.value - dockSlide_.target) < 0.004f) {
        dockSlide_.snap(dockSlide_.target);
        dockStillActive = false;
    }

    if (dockWasMoving || dockStillActive) {
        applyDockPositionImmediate();
        if (!dockStillActive && data_.config.dockSide != DockSide::None && !dockExpanded_) {
            ShowWindow(hwnd_, SW_HIDE);
            showDockPill();
        }
    }

    if (otherActive) {
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }

    if (!otherActive && !dockStillActive) {
        stopAnimTimer();
        if (IsWindowVisible(hwnd_)) {
            layoutControls();
            RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
}

RECT MainWindow::getMonitorWorkArea() const {
    HMONITOR hMon = MonitorFromWindow(hwnd_ ? hwnd_ : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) return mi.rcWork;
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    return wa;
}

void MainWindow::createDockPillWindow() {
    if (hDockPill_) return;
    static bool pillRegistered = false;
    if (!pillRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = MainWindow::DockPillWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        wc.lpszClassName = L"AuraNoteDockPill";
        RegisterClassExW(&wc);
        pillRegistered = true;
    }

    hDockPill_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"AuraNoteDockPill", L"",
        WS_POPUP,
        0, 0, 14, 56,
        nullptr, nullptr, GetModuleHandleW(nullptr), this);

    if (hDockPill_) {
        win_effects::disableWindowTransitions(hDockPill_);
    }
}

void MainWindow::updateDockPillVisual() {
    if (!hDockPill_ || data_.config.dockSide == DockSide::None) return;

    RECT wa = getMonitorWorkArea();
    float scale = win_effects::getDpiScale(hwnd_);
    int w = std::max<int>(6, static_cast<int>(std::lround(DOCK_PILL_HIT_W * scale)));
    int h = std::max<int>(44, static_cast<int>(std::lround(DOCK_PILL_HIT_H * scale)));

    int cardH = std::max<int>(320, data_.config.mainRect.bottom - data_.config.mainRect.top);
    int cardY = std::clamp<int>(data_.config.mainRect.top, wa.top, std::max<int>(wa.top, wa.bottom - cardH));
    int pillY = std::clamp<int>(cardY + (cardH - h) / 2, wa.top + 8, std::max<int>(wa.top + 8, wa.bottom - h - 8));
    int pillX = (data_.config.dockSide == DockSide::Left) ? wa.left : (wa.right - w);

    HDC screenDc = GetDC(nullptr);
    gfx::DibSurface surf;
    if (screenDc && surf.ensure(screenDc, w, h)) {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(surf.bits));
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.ScaleTransform(scale, scale);

        // Near-invisible 1-alpha hit layer so hover catches cleanly without drawing any grey bar
        g.Clear(Gdiplus::Color(1, 0, 0, 0));

        float pillW = 5.0f;
        float pillH = 98.0f;
        float px = (data_.config.dockSide == DockSide::Left) ? 1.0f : (DOCK_PILL_HIT_W - 1.0f - pillW);
        float py = (DOCK_PILL_HIT_H - pillH) * 0.5f;

        Gdiplus::Color blueCol = isDark_ ? Gdiplus::Color(240, 10, 132, 255)
                                         : Gdiplus::Color(240, 0, 122, 255);
        Gdiplus::SolidBrush pillBr(blueCol);
        gfx::fillRoundedRect(g, pillBr, px, py, pillW, pillH, pillW * 0.5f);

        POINT ptDst{pillX, pillY};
        SIZE sz{w, h};
        POINT ptSrc{0, 0};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hDockPill_, screenDc, &ptDst, &sz, surf.memDC, &ptSrc, 0, &bf, ULW_ALPHA);
    }
    if (screenDc) ReleaseDC(nullptr, screenDc);
}

void MainWindow::showDockPill() {
    if (!hDockPill_ || data_.config.dockSide == DockSide::None) return;
    updateDockPillVisual();
    win_effects::applyZOrderMode(hDockPill_, data_.config.zOrder);
    ShowWindow(hDockPill_, SW_SHOWNOACTIVATE);
}

void MainWindow::hideDockPill() {
    pillHoverTracking_ = false;
    if (hDockPill_) {
        KillTimer(hDockPill_, TIMER_PILL_HOVER);
        if (IsWindowVisible(hDockPill_)) {
            ShowWindow(hDockPill_, SW_HIDE);
        }
    }
}

void MainWindow::expandFromDockPill() {
    if (data_.config.dockSide == DockSide::None) return;
    hideDockPill();
    dockExpanded_ = true;
    dockSlide_.target = 1.0f;
    mouseLeftAtTick_ = 0;

    if (!IsWindowVisible(hwnd_)) {
        applyDockPositionImmediate();
        layoutControls();
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
    SetTimer(hwnd_, TIMER_DOCK_CHECK, 50, nullptr);
    startAnimTimer();
}

LRESULT CALLBACK MainWindow::DockPillWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_WINDOWPOSCHANGING:
            win_effects::handleWindowPosChanging(hwnd, reinterpret_cast<WINDOWPOS*>(lParam), self->data_.config.zOrder);
            return 0;
        case WM_MOUSEMOVE:
            if (self->data_.config.dockSide != DockSide::None && !self->dockExpanded_) {
                if (!self->pillHoverTracking_) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    self->pillHoverTracking_ = true;
                    SetTimer(hwnd, TIMER_PILL_HOVER, DOCK_HOVER_DELAY_MS, nullptr);
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            self->pillHoverTracking_ = false;
            KillTimer(hwnd, TIMER_PILL_HOVER);
            return 0;
        case WM_TIMER:
            if (wParam == TIMER_PILL_HOVER) {
                KillTimer(hwnd, TIMER_PILL_HOVER);
                self->pillHoverTracking_ = false;
                if (self->data_.config.dockSide != DockSide::None && !self->dockExpanded_) {
                    POINT pt{};
                    RECT pr{};
                    GetCursorPos(&pt);
                    GetWindowRect(hwnd, &pr);
                    if (PtInRect(&pr, pt)) {
                        self->expandFromDockPill();
                    }
                }
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (self->data_.config.dockSide != DockSide::None && !self->dockExpanded_) {
                self->expandFromDockPill();
            }
            return 0;
        case WM_RBUTTONUP: {
            POINT pt{};
            GetCursorPos(&pt);
            self->openMainMenu(pt);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void MainWindow::applyDockPositionImmediate() {
    if (!hwnd_ || data_.config.dockSide == DockSide::None) return;

    RECT wa = getMonitorWorkArea();
    float scale = win_effects::getDpiScale(hwnd_);
    int w = std::max<int>(290, data_.config.mainRect.right - data_.config.mainRect.left);
    int h = std::max<int>(320, data_.config.mainRect.bottom - data_.config.mainRect.top);
    int y = std::clamp<int>(data_.config.mainRect.top, wa.top, std::max<int>(wa.top, wa.bottom - h));
    int marginPx = static_cast<int>(DOCK_EXPAND_MARGIN_PX * scale);

    float hiddenX = (data_.config.dockSide == DockSide::Left)
        ? static_cast<float>(wa.left - w)
        : static_cast<float>(wa.right);
    float visibleX = (data_.config.dockSide == DockSide::Left)
        ? static_cast<float>(wa.left + marginPx)
        : static_cast<float>(wa.right - w - marginPx);

    int x = static_cast<int>(std::lround(anim::lerp(hiddenX, visibleX, dockSlide_.value)));
    SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::updateDockTarget() {
    if (data_.config.dockSide == DockSide::None) {
        dockExpanded_ = true;
        dockSlide_.target = 1.0f;
        hideDockPill();
        KillTimer(hwnd_, TIMER_DOCK_CHECK);
        if (!IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
    } else if (dockExpanded_) {
        expandFromDockPill();
        return;
    } else {
        dockSlide_.target = 0.0f;
        KillTimer(hwnd_, TIMER_DOCK_CHECK);
    }
    startAnimTimer();
}

void MainWindow::setDockSide(DockSide side) {
    data_.config.dockSide = side;
    if (side != DockSide::None) {
        RECT wr{}, wa = getMonitorWorkArea();
        GetWindowRect(hwnd_, &wr);
        float scale = win_effects::getDpiScale(hwnd_);
        int w = std::max<int>(290, data_.config.mainRect.right - data_.config.mainRect.left);
        int marginPx = static_cast<int>(DOCK_EXPAND_MARGIN_PX * scale);
        float hiddenX = (side == DockSide::Left) ? static_cast<float>(wa.left - w) : static_cast<float>(wa.right);
        float visibleX = (side == DockSide::Left) ? static_cast<float>(wa.left + marginPx) : static_cast<float>(wa.right - w - marginPx);
        float denom = visibleX - hiddenX;
        float curSlide = (std::fabs(denom) > 1.0f) ? anim::clamp01((wr.left - hiddenX) / denom) : 1.0f;
        dockSlide_.snap(curSlide);
        dockExpanded_ = false;
        manualDockAtTick_ = GetTickCount64();
    } else {
        hideDockPill();
        dockExpanded_ = true;
        RECT wa = getMonitorWorkArea();
        int w = std::max<int>(290, data_.config.mainRect.right - data_.config.mainRect.left);
        int h = std::max<int>(320, data_.config.mainRect.bottom - data_.config.mainRect.top);
        int x = std::clamp<int>(data_.config.mainRect.left, wa.left + 12, std::max<int>(wa.left + 12, wa.right - w - 12));
        int y = std::clamp<int>(data_.config.mainRect.top, wa.top + 12, std::max<int>(wa.top + 12, wa.bottom - h - 12));
        data_.config.mainRect = {x, y, x + w, y + h};
        if (!IsWindowVisible(hwnd_)) {
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
        SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    updateDockTarget();
    layoutControls();
    scheduleSave();
}

void MainWindow::switchGroup(const std::wstring& groupId) {
    commitInlineEdit(true);
    data_.config.activeGroupId = groupId;
    if (activeTabKind() == TabKind::Note) {
        std::wstring gid = activeGroup() ? activeGroup()->id : L"notes";
        bool hasNonEmptyOther = false;
        NoteItem* cur = activeNote();
        bool curIsEmpty = (cur && cur->content.find_first_not_of(L" \t\r\n") == std::wstring::npos);
        bool curIsTornOut = false;
        if (cur) {
            curIsTornOut = cur->tornOut;
            for (const auto& c : tornCards_) {
                if (c && c->noteId() == cur->id) { curIsTornOut = true; break; }
            }
        }
        if (curIsEmpty && !curIsTornOut) {
            for (const auto& n : data_.notes) {
                if (n.groupId == gid && n.id != cur->id &&
                    n.content.find_first_not_of(L" \t\r\n") != std::wstring::npos) {
                    hasNonEmptyOther = true;
                    break;
                }
            }
            if (hasNonEmptyOther) {
                std::wstring emptyId = cur->id;
                data_.notes.erase(
                    std::remove_if(data_.notes.begin(), data_.notes.end(),
                                   [&](const NoteItem& n) { return n.id == emptyId; }),
                    data_.notes.end());
                data_.config.activeNoteId.clear();
                activeNote();
            }
        }
    }
    scrollOffset_.snap(0.0f);
    updateTabTarget();
    recomputeTodoLayout(true);
    syncNoteEditorFromModel();
    layoutControls();
    startAnimTimer();
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::addTodoFromQuickInput() {
    int len = GetWindowTextLengthW(hQuickInput_);
    if (len <= 0) return;
    std::wstring text(len + 1, L'\0');
    GetWindowTextW(hQuickInput_, &text[0], len + 1);
    text.resize(len);

    size_t a = text.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) {
        SetWindowTextW(hQuickInput_, L"");
        return;
    }
    size_t b = text.find_last_not_of(L" \t\r\n");
    text = text.substr(a, b - a + 1);

    TodoItem item;
    item.id = storage::generateId();
    item.groupId = activeGroup() ? activeGroup()->id : L"todos";
    item.text = std::move(text);
    item.createdAt = item.updatedAt = storage::nowEpochSec();

    data_.todos.push_back(std::move(item));
    SetWindowTextW(hQuickInput_, L"");
    recomputeTodoLayout(false);
    layoutControls();
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::beginInlineEdit(const std::wstring& todoId) {
    commitInlineEdit(true);
    TodoItem* found = nullptr;
    for (auto& t : data_.todos) {
        if (t.id == todoId) { found = &t; break; }
    }
    if (!found) return;

    for (const auto& row : todoRows_) {
        if (row.id == todoId) {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            float scale = win_effects::getDpiScale(hwnd_);
            float w = (rc.right - rc.left) / scale;
            float baseY = HEADER_H + 56.0f - scrollOffset_.value + row.y;
            bool hasMeta = (found->pinned || (found->hasReminder && !found->done));
            float topOff = hasMeta ? 24.0f : 10.0f;
            editingTodoId_ = todoId;
            editingTodoRect_ = {PAD_X + 38.0f, baseY + topOff, w - PAD_X - 72.0f, baseY + row.height - 6.0f};
            SetWindowTextW(hInlineEdit_, found->text.c_str());
            layoutControls();
            SetFocus(hInlineEdit_);
            SendMessageW(hInlineEdit_, EM_SETSEL, 0, -1);
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }
    }
}

void MainWindow::commitInlineEdit(bool save) {
    if (editingTodoId_.empty()) return;
    std::wstring id = editingTodoId_;
    editingTodoId_.clear();
    ShowWindow(hInlineEdit_, SW_HIDE);

    if (save) {
        int len = GetWindowTextLengthW(hInlineEdit_);
        std::wstring text(len + 1, L'\0');
        GetWindowTextW(hInlineEdit_, &text[0], len + 1);
        text.resize(len);
        size_t a = text.find_first_not_of(L" \t\r\n");
        if (a != std::wstring::npos) {
            size_t b = text.find_last_not_of(L" \t\r\n");
            text = text.substr(a, b - a + 1);
            for (auto& t : data_.todos) {
                if (t.id == id) {
                    t.text = text;
                    t.updatedAt = storage::nowEpochSec();
                    break;
                }
            }
            recomputeTodoLayout(false);
            scheduleSave();
        }
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::createNewNote() {
    NoteItem n;
    n.id = storage::generateId();
    n.groupId = activeGroup() ? activeGroup()->id : L"notes";
    n.title = L"新笔记";
    n.content = L"";
    n.createdAt = n.updatedAt = storage::nowEpochSec();
    n.accent = static_cast<AccentColor>(1 + (data_.notes.size() % 4));
    n.tornZOrder = data_.config.zOrder;

    RECT mainR{};
    GetWindowRect(hwnd_, &mainR);
    n.tornRect = {mainR.right + 20, mainR.top + 20, mainR.right + 320, mainR.top + 300};

    data_.config.activeNoteId = n.id;
    data_.notes.insert(data_.notes.begin(), std::move(n));
    syncNoteEditorFromModel();
    layoutControls();
    SetFocus(hNoteEdit_);
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::selectNote(const std::wstring& noteId) {
    data_.config.activeNoteId = noteId;
    syncNoteEditorFromModel();
    layoutControls();
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::deleteNote(const std::wstring& noteId) {
    for (auto it = tornCards_.begin(); it != tornCards_.end(); ++it) {
        if ((*it)->noteId() == noteId) {
            (*it)->destroy();
            tornCards_.erase(it);
            break;
        }
    }
    data_.notes.erase(
        std::remove_if(data_.notes.begin(), data_.notes.end(), [&](const NoteItem& n) { return n.id == noteId; }),
        data_.notes.end());
    if (data_.config.activeNoteId == noteId) {
        data_.config.activeNoteId.clear();
        activeNote();
    }
    syncNoteEditorFromModel();
    layoutControls();
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::tearOutNote(const std::wstring& noteId) {
    NoteItem* target = nullptr;
    for (auto& n : data_.notes) {
        if (n.id == noteId) { target = &n; break; }
    }
    if (!target) return;

    for (auto& c : tornCards_) {
        if (c && c->noteId() == noteId) {
            SetWindowPos(c->hwnd(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            return;
        }
    }

    target->tornOut = true;
    RECT wa = getMonitorWorkArea();
    RECT mr{};
    GetWindowRect(hwnd_, &mr);
    int w = 300, h = 280;
    int x = (mr.right + 16 + w <= wa.right) ? (mr.right + 16) : std::max<int>(wa.left + 16, mr.left - w - 16);
    int y = std::clamp<int>(mr.top + 20, wa.top + 16, wa.bottom - h - 16);
    target->tornRect = {x, y, x + w, y + h};

    NoteCardCallbacks cb;
    cb.getNote = [this](const std::wstring& id) -> NoteItem* {
        for (auto& n : data_.notes) if (n.id == id) return &n;
        return nullptr;
    };
    cb.onChanged = [this](const std::wstring& id) {
        if (activeNote() && activeNote()->id == id) syncNoteEditorFromModel();
        InvalidateRect(hwnd_, nullptr, FALSE);
        scheduleSave();
    };
    cb.onClosed = [this](const std::wstring& id) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        scheduleSave();
        PostMessageW(hwnd_, WM_APP + 50, 0, 0);
    };
    cb.isDark = [this]() { return isDark_; };

    auto card = std::make_unique<NoteCardWindow>(noteId, std::move(cb));
    if (card->create()) {
        tornCards_.push_back(std::move(card));
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    scheduleSave();
}

void MainWindow::syncNoteEditorFromModel() {
    if (!hNoteEdit_) return;
    NoteItem* n = activeNote();
    suppressNoteChange_ = true;
    SetWindowTextW(hNoteEdit_, n ? n->content.c_str() : L"");
    suppressNoteChange_ = false;
}

void MainWindow::scheduleSave() {
    SetTimer(hwnd_, TIMER_SAVE, 450, nullptr);
}

void MainWindow::showBuiltInReminderToast(const TodoItem& t) {
    ReminderToastCallbacks cb;
    cb.onMarkDone = [this](const std::wstring& todoId) {
        for (auto& item : data_.todos) {
            if (item.id == todoId) {
                item.done = true;
                item.pinned = false;
                item.hasReminder = false;
                item.reminderEpochSec = 0;
                item.reminderFired = false;
                item.updatedAt = storage::nowEpochSec();
                sound::playCompleteChime();
                break;
            }
        }
        recomputeTodoLayout(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
        scheduleSave();
    };
    cb.onSnooze = [this](const std::wstring& todoId, int snoozeSec) {
        int64_t now = storage::nowEpochSec();
        for (auto& item : data_.todos) {
            if (item.id == todoId) {
                item.hasReminder = true;
                item.reminderEpochSec = now + snoozeSec;
                item.reminderFired = false;
                item.updatedAt = now;
                break;
            }
        }
        recomputeTodoLayout(false);
        InvalidateRect(hwnd_, nullptr, FALSE);
        scheduleSave();
    };
    cb.onClosed = [this](const std::wstring&) {
        PostMessageW(hwnd_, WM_APP + 51, 0, 0);
    };

    int slot = static_cast<int>(reminderToasts_.size());
    auto toast = std::make_unique<ReminderToastWindow>(
        t.id, t.text, t.reminderEpochSec, isDark_, slot, std::move(cb), hwnd_);
    if (toast->create()) {
        reminderToasts_.push_back(std::move(toast));
    }
}

void MainWindow::checkReminders() {
    int64_t now = storage::nowEpochSec();
    bool changed = false;
    bool useSystem = win_effects::areSystemNotificationsEnabled();
    for (auto& t : data_.todos) {
        if (!t.done && t.hasReminder && !t.reminderFired && t.reminderEpochSec > 0 && now >= t.reminderEpochSec) {
            t.reminderFired = true;
            changed = true;
            bool sent = false;
            if (useSystem) {
                sent = tray_.showBalloon(L"AuraNote 待办提醒", t.text);
            }
            if (!sent) {
                showBuiltInReminderToast(t);
            }
        }
    }
    if (changed) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        scheduleSave();
    }
}

void MainWindow::wakeFromTray() {
    visible_ = true;
    if (data_.config.dockSide != DockSide::None) {
        expandFromDockPill();
    } else if (!IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_SHOW);
    }
    temporarilyRaised_ = true;
    SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(hwnd_);
}

void MainWindow::updateTooltip(ClickTarget::Kind kind, const std::wstring& id) {
    if (!hTooltip_) return;
    std::wstring tip;
    switch (kind) {
        case ClickTarget::DockBtn:
            tip = (data_.config.dockSide == DockSide::None)
                ? L"靠边自动隐藏（点击吸附到屏幕边缘）"
                : L"取消贴边吸附（恢复自由悬浮）";
            break;
        case ClickTarget::ZOrderBtn:
            tip = (data_.config.zOrder == ZOrderMode::AlwaysOnTop)
                ? L"已置顶"
                : L"未置顶";
            break;
        case ClickTarget::MenuBtn:
            tip = L"更多设置（主题 / 自启动 / 退出）";
            break;
        case ClickTarget::TodoCheck:
            tip = L"标记完成 / 取消完成";
            break;
        case ClickTarget::TodoPin:
            tip = L"置顶 / 取消置顶此待办";
            break;
        case ClickTarget::TodoBell:
            tip = L"设置或修改定时提醒";
            break;
        case ClickTarget::TodoDelete:
            tip = L"删除此待办";
            break;
        case ClickTarget::CompletedHeader:
            tip = data_.config.completedCollapsed ? L"展开已完成事项" : L"折叠已完成事项";
            break;
        case ClickTarget::NoteAddBtn:
            tip = L"新建一篇笔记";
            break;
        case ClickTarget::NoteTearBtn:
            tip = L"将当前笔记撕出为独立桌面便签";
            break;
        case ClickTarget::NoteDelBtn:
            tip = L"删除当前笔记";
            break;
        default:
            break;
    }

    if (tip != lastTooltipText_) {
        lastTooltipText_ = tip;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.hwnd = hwnd_;
        ti.uId = reinterpret_cast<UINT_PTR>(hwnd_);
        ti.lpszText = const_cast<LPWSTR>(lastTooltipText_.c_str());
        SendMessageW(hTooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
        if (lastTooltipText_.empty()) {
            SendMessageW(hTooltip_, TTM_POP, 0, 0);
        }
    }
}

void MainWindow::openMainMenu(POINT screenPt) {
    inModalMenu_ = true;
    HMENU root = CreatePopupMenu();

    HMENU hTheme = CreatePopupMenu();
    AppendMenuW(hTheme, MF_STRING | (data_.config.theme == ThemeMode::Auto ? MF_CHECKED : 0), 301, L"跟随系统");
    AppendMenuW(hTheme, MF_STRING | (data_.config.theme == ThemeMode::Light ? MF_CHECKED : 0), 302, L"浅色毛玻璃");
    AppendMenuW(hTheme, MF_STRING | (data_.config.theme == ThemeMode::Dark ? MF_CHECKED : 0), 303, L"深色毛玻璃");

    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(hTheme), L"主题外观");
    AppendMenuW(root, MF_STRING | (storage::isAutoStartEnabled() ? MF_CHECKED : 0), 403, L"开机自启动");
    AppendMenuW(root, MF_STRING, 404, L"打开数据目录");
    AppendMenuW(root, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(root, MF_STRING, 405, L"退出 AuraNote");

    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(root, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
    DestroyMenu(root);
    inModalMenu_ = false;

    switch (cmd) {
        case 301: data_.config.theme = ThemeMode::Auto; refreshTheme(true); scheduleSave(); break;
        case 302: data_.config.theme = ThemeMode::Light; refreshTheme(true); scheduleSave(); break;
        case 303: data_.config.theme = ThemeMode::Dark; refreshTheme(true); scheduleSave(); break;
        case 403: {
            bool cur = storage::isAutoStartEnabled();
            storage::setAutoStartEnabled(!cur);
            data_.config.autoStart = !cur;
            break;
        }
        case 404: {
            std::wstring dir = storage::getDataDir();
            ShellExecuteW(hwnd_, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case 405:
            storage::saveData(data_);
            PostQuitMessage(0);
            break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::openGroupContextMenu(const std::wstring& groupId, POINT screenPt) {
    if (activeTabKind() == TabKind::Todo) {
        inModalMenu_ = true;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"清空已完成待办");
        SetForegroundWindow(hwnd_);
        int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, screenPt.x, screenPt.y, 0, hwnd_, nullptr);
        DestroyMenu(m);
        inModalMenu_ = false;
        if (cmd == 1) {
            data_.todos.erase(
                std::remove_if(data_.todos.begin(), data_.todos.end(), [&](const TodoItem& t) {
                    return t.groupId == groupId && t.done;
                }),
                data_.todos.end());
            recomputeTodoLayout(false);
            InvalidateRect(hwnd_, nullptr, FALSE);
            scheduleSave();
        }
    }
}

MainWindow::ClickTarget MainWindow::hitTestPoint(POINT pt) const {
    float scale = win_effects::getDpiScale(hwnd_);
    float x = pt.x / scale;
    float y = pt.y / scale;
    for (auto it = hitTargets_.rbegin(); it != hitTargets_.rend(); ++it) {
        const auto& r = it->rect;
        if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom) {
            return *it;
        }
    }
    if (y >= 0 && y <= HEADER_H) {
        return {ClickTarget::HeaderDrag, L"", -1, {}};
    }
    return {};
}

void MainWindow::render(HDC paintDc) {
    ensureResources();

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;
    if (!surface_.ensure(paintDc, cw, ch)) return;

    const GroupTab* ag = activeGroup();
    theme::Palette pal = theme::buildPalette(isDark_, ag ? ag->accent : AccentColor::SkyBlue);

    float scale = win_effects::getDpiScale(hwnd_);
    float w = cw / scale;
    float h = ch / scale;

    hitTargets_.clear();

    Gdiplus::Bitmap bmp(cw, ch, cw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(surface_.bits));
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale, scale);

    // Fill entire client rect with translucent glass tint -> Win11 DWMWCP_ROUND clips cleanly
    g.Clear(pal.glassTint);

    // Subtle 1px Apple glass hairline inner border matching 8px rounded corners
    Gdiplus::Pen borderPen(pal.glassBorder, 1.0f);
    gfx::drawRoundedRect(g, borderPen, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f);

    renderHeader(g, pal, w);

    Gdiplus::Pen divPen(pal.divider, 1.0f);
    g.DrawLine(&divPen, PAD_X, HEADER_H, w - PAD_X, HEADER_H);

    if (activeTabKind() == TabKind::Todo) {
        renderTodoView(g, pal, w, h);
    } else {
        renderNoteView(g, pal, w, h);
    }

    surface_.blitTo(paintDc);
}

void MainWindow::renderHeader(Gdiplus::Graphics& g, const theme::Palette& pal, float w) {
    size_t count = std::min<size_t>(data_.groups.size(), 3);
    float segW = count * 72.0f + 6.0f + (count > 1 ? (count - 1) * 2.0f : 0.0f);

    Gdiplus::SolidBrush trackBr(pal.segmentTrack);
    gfx::fillRoundedRect(g, trackBr, PAD_X, 9.0f, segW, 28.0f, 9.0f);

    // Animated sliding thumb pill
    Gdiplus::SolidBrush thumbBr(pal.segmentThumb);
    gfx::fillRoundedRect(g, thumbBr, tabThumbX_.value, 11.5f, tabThumbW_.value, 23.0f, 7.0f);

    Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    float gx = PAD_X + 3.0f;
    for (size_t i = 0; i < count; ++i) {
        const auto& grp = data_.groups[i];
        gfx::RectF hitR{gx, 10.0f, gx + 72.0f, 36.0f};
        bool active = (grp.id == data_.config.activeGroupId);
        if (fontTitle_) {
            Gdiplus::SolidBrush tb(active ? pal.textPrimary : pal.textSecondary);
            g.DrawString(grp.name.c_str(), static_cast<INT>(grp.name.size()), fontTitle_.get(),
                         Gdiplus::RectF(gx, 10.0f, 72.0f, 26.0f), &sf, &tb);
        }
        hitTargets_.push_back({ClickTarget::GroupTabBtn, grp.id, static_cast<int>(i), hitR});
        gx += 74.0f;
    }

    struct IconBtn { ClickTarget::Kind kind; float x; };
    float rx = w - PAD_X - 24.0f;
    IconBtn btns[3] = {
        {ClickTarget::MenuBtn, rx},
        {ClickTarget::ZOrderBtn, rx - 28.0f},
        {ClickTarget::DockBtn, rx - 56.0f}
    };

    for (const auto& b : btns) {
        gfx::RectF br{b.x, 10.0f, b.x + 24.0f, 36.0f};
        bool isPinnedTop = (b.kind == ClickTarget::ZOrderBtn && data_.config.zOrder == ZOrderMode::AlwaysOnTop);
        if (isPinnedTop) {
            Gdiplus::SolidBrush actBg(gfx::scaleAlpha(pal.accent, 0.14f));
            gfx::fillRoundedRect(g, actBg, b.x, 10.0f, 24.0f, 26.0f, 6.0f);
        }
        if (hoveredKind_ == b.kind) {
            Gdiplus::SolidBrush hb(pal.hoverPill);
            gfx::fillRoundedRect(g, hb, b.x, 10.0f, 24.0f, 26.0f, 6.0f);
        }
        hitTargets_.push_back({b.kind, L"", -1, br});

        float cx = b.x + 12.0f;
        float cy = 23.0f;

        if (b.kind == ClickTarget::DockBtn) {
            Gdiplus::Color c = (data_.config.dockSide != DockSide::None) ? pal.accent : pal.textSecondary;
            Gdiplus::Pen p(c, 1.35f);
            gfx::drawRoundedRect(g, p, cx - 6.0f, cy - 5.0f, 12.0f, 10.0f, 2.0f);
            float barX = (data_.config.dockSide == DockSide::Left) ? (cx - 3.0f) : (cx + 3.0f);
            g.DrawLine(&p, barX, cy - 4.5f, barX, cy + 4.5f);
        } else if (b.kind == ClickTarget::ZOrderBtn) {
            Gdiplus::Color c = isPinnedTop ? pal.accent : pal.textSecondary;
            gfx::drawPushpin(g, cx, cy, c, isPinnedTop);
        } else if (b.kind == ClickTarget::MenuBtn) {
            Gdiplus::SolidBrush sb(pal.textSecondary);
            g.FillEllipse(&sb, cx - 5.9f, cy - 1.4f, 2.8f, 2.8f);
            g.FillEllipse(&sb, cx - 1.4f, cy - 1.4f, 2.8f, 2.8f);
            g.FillEllipse(&sb, cx + 3.1f, cy - 1.4f, 2.8f, 2.8f);
        }
    }
}

void MainWindow::renderTodoView(Gdiplus::Graphics& g, const theme::Palette& pal, float w, float h) {
    // Quick-add rounded Apple input pill
    Gdiplus::SolidBrush cardBr(pal.cardBg);
    Gdiplus::Pen divPen(pal.divider, 1.0f);
    gfx::fillRoundedRect(g, cardBr, PAD_X, HEADER_H + 8.0f, w - PAD_X * 2, 36.0f, 10.0f);
    gfx::drawRoundedRect(g, divPen, PAD_X, HEADER_H + 8.0f, w - PAD_X * 2, 36.0f, 10.0f);

    Gdiplus::Pen plusPen(pal.accent, 1.8f);
    float px = PAD_X + 16.0f, py = HEADER_H + 26.0f;
    g.DrawLine(&plusPen, px - 5.0f, py, px + 5.0f, py);
    g.DrawLine(&plusPen, px, py - 5.0f, px, py + 5.0f);

    Gdiplus::RectF clipRect(0.0f, HEADER_H + 52.0f, w, std::max(10.0f, h - HEADER_H - 60.0f));
    g.SetClip(clipRect);

    float listTop = HEADER_H + 56.0f - scrollOffset_.value;
    int64_t now = storage::nowEpochSec();

    Gdiplus::StringFormat sfTypo(Gdiplus::StringFormat::GenericTypographic());
    sfTypo.SetFormatFlags(sfTypo.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

    Gdiplus::StringFormat sfCenter(Gdiplus::StringFormat::GenericTypographic());
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfLeftMid(Gdiplus::StringFormat::GenericTypographic());
    sfLeftMid.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfLeftMid.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    for (const auto& row : todoRows_) {
        if (row.isCompletedHeader) {
            float ry = listTop + row.y;
            if (ry + row.height < clipRect.Y || ry > clipRect.Y + clipRect.Height) continue;

            gfx::RectF hr{PAD_X, ry, w - PAD_X, ry + row.height};
            hitTargets_.push_back({ClickTarget::CompletedHeader, L"", -1, hr});

            Gdiplus::Pen chevPen(pal.textMuted, 1.5f);
            float cx = PAD_X + 10.0f, cy = ry + 15.0f;
            if (data_.config.completedCollapsed) {
                g.DrawLine(&chevPen, cx - 2.0f, cy - 4.0f, cx + 3.0f, cy);
                g.DrawLine(&chevPen, cx + 3.0f, cy, cx - 2.0f, cy + 4.0f);
            } else {
                g.DrawLine(&chevPen, cx - 4.0f, cy - 2.0f, cx, cy + 3.0f);
                g.DrawLine(&chevPen, cx, cy + 3.0f, cx + 4.0f, cy - 2.0f);
            }

            wchar_t hdrTxt[64];
            std::swprintf(hdrTxt, 64, L"已完成 (%d)", row.completedCount);
            if (fontSmall_) {
                Gdiplus::SolidBrush tb(pal.textSecondary);
                g.DrawString(hdrTxt, static_cast<INT>(wcslen(hdrTxt)), fontSmall_.get(),
                             Gdiplus::RectF(PAD_X + 22.0f, ry, w - PAD_X * 2 - 22.0f, row.height), &sfLeftMid, &tb);
            }
            continue;
        }

        const TodoItem* item = nullptr;
        for (const auto& t : data_.todos) {
            if (t.id == row.id) { item = &t; break; }
        }
        if (!item) continue;

        auto& vis = todoVis_[item->id];
        float ry = listTop + vis.y.value;
        float rh = vis.height.value;
        if (ry + rh < clipRect.Y - 24.0f || ry > clipRect.Y + clipRect.Height + 24.0f) continue;

        float cardW = w - PAD_X * 2;
        gfx::fillRoundedRect(g, cardBr, PAD_X, ry, cardW, rh, 10.0f);

        if (vis.hover.value > 0.01f) {
            Gdiplus::SolidBrush hb(gfx::scaleAlpha(pal.hoverPill, vis.hover.value * 0.7f));
            gfx::fillRoundedRect(g, hb, PAD_X, ry, cardW, rh, 10.0f);
        }

        hitTargets_.push_back({ClickTarget::TodoRow, item->id, -1, {PAD_X, ry, w - PAD_X, ry + rh}});

        // Exact vertical layout for Chinese text; center checkbox & right action icons vertically in card
        bool hasMeta = (item->pinned || (item->hasReminder && !item->done));
        float textTop = hasMeta ? (ry + 25.0f)
                                : ((vis.textH <= singleLineH_ * 1.35f) ? (ry + (rh - vis.textH) * 0.5f) : (ry + 10.0f));
        float chkCx = PAD_X + 20.0f;
        float chkCy = ry + rh * 0.5f;

        float cProgress = vis.check.value;
        hitTargets_.push_back({ClickTarget::TodoCheck, item->id, -1, {PAD_X + 4.0f, ry + 2.0f, PAD_X + 36.0f, ry + rh - 2.0f}});

        if (cProgress > 0.02f) {
            float fillR = 8.5f * (0.6f + 0.4f * anim::easeOutCubic(cProgress));
            Gdiplus::SolidBrush fb(gfx::scaleAlpha(pal.accent, cProgress));
            g.FillEllipse(&fb, chkCx - fillR, chkCy - fillR, fillR * 2.0f, fillR * 2.0f);
        }
        Gdiplus::Pen ringPen((cProgress > 0.5f) ? pal.accent : pal.textMuted, 1.5f);
        g.DrawEllipse(&ringPen, chkCx - 8.5f, chkCy - 8.5f, 17.0f, 17.0f);

        if (cProgress > 0.25f) {
            float ckAlpha = anim::clamp01((cProgress - 0.25f) / 0.75f);
            Gdiplus::Pen ckPen(Gdiplus::Color(static_cast<BYTE>(ckAlpha * 255.0f), 255, 255, 255), 1.7f);
            ckPen.SetStartCap(Gdiplus::LineCapRound);
            ckPen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&ckPen, chkCx - 3.8f, chkCy + 0.3f, chkCx - 1.0f, chkCy + 3.2f);
            g.DrawLine(&ckPen, chkCx - 1.0f, chkCy + 3.2f, chkCx + 4.2f, chkCy - 2.8f);
        }

        // Metadata row (Pinned badge + Reminder)
        if (hasMeta) {
            float badgeX = PAD_X + 38.0f;
            if (item->pinned) {
                Gdiplus::SolidBrush pb(pal.pinBadgeBg);
                gfx::fillRoundedRect(g, pb, badgeX, ry + 5.5f, 34.0f, 17.0f, 4.0f);
                if (fontTiny_) {
                    Gdiplus::SolidBrush ptb(pal.pinBadgeText);
                    g.DrawString(L"置顶", 2, fontTiny_.get(),
                                 Gdiplus::RectF(badgeX, ry + 5.0f, 34.0f, 17.0f), &sfCenter, &ptb);
                }
                badgeX += 40.0f;
            }
            if (item->hasReminder && !item->done && fontTiny_) {
                bool overdue = (item->reminderEpochSec > 0 && now >= item->reminderEpochSec);
                Gdiplus::SolidBrush rb(overdue ? pal.danger : pal.accent);
                std::wstring remStr = L"⏰ " + formatShortTime(item->reminderEpochSec);
                g.DrawString(remStr.c_str(), static_cast<INT>(remStr.size()), fontTiny_.get(),
                             Gdiplus::RectF(badgeX, ry + 5.5f, std::max(40.0f, w - PAD_X - 78.0f - badgeX), 17.0f), &sfLeftMid, &rb);
            }
        }

        // Todo text
        if (editingTodoId_ != item->id && fontBody_) {
            float textLeft = PAD_X + 38.0f;
            float textRight = w - PAD_X - 78.0f;
            float textMaxW = std::max(40.0f, textRight - textLeft);

            Gdiplus::SolidBrush tb(gfx::scaleAlpha(pal.textPrimary, anim::lerp(1.0f, 0.42f, cProgress)));
            Gdiplus::RectF tr(textLeft, textTop, textMaxW, std::max(singleLineH_, ry + rh - 6.0f - textTop));
            g.DrawString(item->text.c_str(), static_cast<INT>(item->text.size()), fontBody_.get(), tr, &sfTypo, &tb);

            // Animated strikethrough across every wrapped visual line
            if (cProgress > 0.05f) {
                Gdiplus::StringFormat sfLine(Gdiplus::StringFormat::GenericTypographic());
                sfLine.SetFormatFlags(sfLine.GetFormatFlags() |
                                      Gdiplus::StringFormatFlagsMeasureTrailingSpaces |
                                      Gdiplus::StringFormatFlagsLineLimit);
                float lineStep = std::max(singleLineH_, fontBody_->GetHeight(&g));
                float maxTextH = std::max(singleLineH_, ry + rh - 6.0f - textTop);
                float easeP = anim::easeOutCubic(cProgress);
                Gdiplus::Pen stPen(gfx::scaleAlpha(pal.textMuted, 0.75f * cProgress), 1.3f);

                size_t offset = 0;
                int lineIdx = 0;
                const size_t totalLen = item->text.size();
                while (offset < totalLen && lineIdx * lineStep < maxTextH) {
                    Gdiplus::RectF lineBound{};
                    INT charsFitted = 0;
                    INT linesFilled = 0;
                    INT rem = static_cast<INT>(totalLen - offset);
                    g.MeasureString(item->text.c_str() + offset, rem, fontBody_.get(),
                                    Gdiplus::RectF(0.0f, 0.0f, textMaxW, lineStep * 1.15f),
                                    &sfLine, &lineBound, &charsFitted, &linesFilled);
                    if (charsFitted <= 0) break;
                    float lineW = std::min(lineBound.Width, textMaxW) * easeP;
                    if (lineW > 0.5f) {
                        float strikeY = textTop + lineIdx * lineStep + lineStep * 0.52f;
                        g.DrawLine(&stPen, textLeft, strikeY, textLeft + lineW, strikeY);
                    }
                    offset += static_cast<size_t>(charsFitted);
                    ++lineIdx;
                }
            }
        }

        // Right-side hover quick actions: active tasks show Pin/Bell/Delete; completed tasks only show Delete
        bool hasActiveBadge = (!item->done && (item->pinned || item->hasReminder));
        float actAlpha = std::max(vis.hover.value, hasActiveBadge ? 0.38f : 0.0f);
        if (actAlpha > 0.02f) {
            float bx = w - PAD_X - 24.0f;
            float by = chkCy;

            // Delete X (register hit target only when actually visible on hover)
            if (vis.hover.value > 0.05f) {
                hitTargets_.push_back({ClickTarget::TodoDelete, item->id, -1, {bx, by - 11.0f, bx + 20.0f, by + 11.0f}});
                Gdiplus::Pen dp(gfx::scaleAlpha(pal.danger, vis.hover.value * 0.9f), 1.4f);
                float cx = bx + 10.0f;
                g.DrawLine(&dp, cx - 3.5f, by - 3.5f, cx + 3.5f, by + 3.5f);
                g.DrawLine(&dp, cx + 3.5f, by - 3.5f, cx - 3.5f, by + 3.5f);
            }

            if (!item->done) {
                // Alarm clock reminder
                float rx = bx - 22.0f;
                float bellA = item->hasReminder ? std::max(0.85f, vis.hover.value) : vis.hover.value;
                if (bellA > 0.05f) {
                    hitTargets_.push_back({ClickTarget::TodoBell, item->id, -1, {rx, by - 11.0f, rx + 20.0f, by + 11.0f}});
                    Gdiplus::Color acCol = gfx::scaleAlpha(item->hasReminder ? pal.accent : pal.textSecondary, bellA);
                    gfx::drawAlarmClock(g, rx + 10.0f, by, acCol);
                }

                // Pin
                float px2 = rx - 22.0f;
                float pinA = item->pinned ? std::max(0.85f, vis.hover.value) : vis.hover.value;
                if (pinA > 0.05f) {
                    hitTargets_.push_back({ClickTarget::TodoPin, item->id, -1, {px2, by - 11.0f, px2 + 20.0f, by + 11.0f}});
                    Gdiplus::Color pc = gfx::scaleAlpha(item->pinned ? pal.pinBadgeText : pal.textSecondary, pinA);
                    Gdiplus::Pen pp(pc, 1.4f);
                    Gdiplus::SolidBrush pb(pc);
                    float cx = px2 + 10.0f;
                    if (item->pinned) g.FillEllipse(&pb, cx - 3.2f, by - 5.2f, 6.4f, 6.4f);
                    else g.DrawEllipse(&pp, cx - 3.2f, by - 5.2f, 6.4f, 6.4f);
                    g.DrawLine(&pp, cx, by + 1.2f, cx, by + 5.5f);
                }
            }
        }
    }

    g.ResetClip();
}

void MainWindow::renderNoteView(Gdiplus::Graphics& g, const theme::Palette& pal, float w, float h) {
    float ny = HEADER_H + 10.0f;
    float curX = PAD_X;
    float rightLimit = w - PAD_X - 108.0f;

    std::wstring gid = activeGroup() ? activeGroup()->id : L"notes";
    NoteItem* curNote = activeNote();

    Gdiplus::StringFormat sfCenter(Gdiplus::StringFormat::GenericTypographic());
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    for (size_t i = 0; i < data_.notes.size(); ++i) {
        const auto& n = data_.notes[i];
        if (n.groupId != gid) continue;
        std::wstring label = n.title.empty() ? L"新笔记" : n.title;
        if (label.size() > 7) {
            label.resize(6);
            label += L"…";
        }
        float pillW = std::clamp(20.0f + label.size() * 11.0f, 52.0f, 96.0f);
        if (curX + pillW > rightLimit) break;

        bool sel = (curNote && curNote->id == n.id);
        Gdiplus::SolidBrush pbr(sel ? pal.accentSoft : pal.segmentTrack);
        gfx::fillRoundedRect(g, pbr, curX, ny, pillW, 26.0f, 8.0f);

        if (fontSmall_) {
            Gdiplus::SolidBrush tb(sel ? pal.accent : pal.textSecondary);
            g.DrawString(label.c_str(), static_cast<INT>(label.size()), fontSmall_.get(),
                         Gdiplus::RectF(curX, ny, pillW, 26.0f), &sfCenter, &tb);
        }
        hitTargets_.push_back({ClickTarget::NotePill, n.id, static_cast<int>(i), {curX, ny, curX + pillW, ny + 26.0f}});
        curX += pillW + 6.0f;
    }

    float actX = w - PAD_X - 104.0f;
    struct NoteAct { ClickTarget::Kind k; const wchar_t* txt; float x; float bw; Gdiplus::Color col; };
    NoteAct acts[3] = {
        {ClickTarget::NoteAddBtn, L"+ 新建", actX, 46.0f, pal.accent},
        {ClickTarget::NoteTearBtn, L"撕出", actX + 50.0f, 34.0f, pal.textPrimary},
        {ClickTarget::NoteDelBtn, L"×", actX + 88.0f, 18.0f, pal.danger}
    };
    for (const auto& a : acts) {
        Gdiplus::SolidBrush abr(hoveredKind_ == a.k ? pal.hoverPill : pal.segmentTrack);
        gfx::fillRoundedRect(g, abr, a.x, ny, a.bw, 26.0f, 7.0f);
        if (fontSmall_) {
            Gdiplus::SolidBrush tb(a.col);
            g.DrawString(a.txt, static_cast<INT>(wcslen(a.txt)), fontSmall_.get(),
                         Gdiplus::RectF(a.x, ny, a.bw, 26.0f), &sfCenter, &tb);
        }
        hitTargets_.push_back({a.k, curNote ? curNote->id : L"", -1, {a.x, ny, a.x + a.bw, ny + 26.0f}});
    }

    // Elevated note card behind EDIT control
    Gdiplus::SolidBrush cardBr(pal.cardBg);
    Gdiplus::Pen divPen(pal.divider, 1.0f);
    float cardH = std::max(40.0f, h - HEADER_H - 74.0f);
    gfx::fillRoundedRect(g, cardBr, PAD_X, HEADER_H + 44.0f, w - PAD_X * 2, cardH, 12.0f);
    gfx::drawRoundedRect(g, divPen, PAD_X, HEADER_H + 44.0f, w - PAD_X * 2, cardH, 12.0f);

    Gdiplus::StringFormat sfLeftMid(Gdiplus::StringFormat::GenericTypographic());
    sfLeftMid.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfLeftMid.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    if (curNote && fontTiny_) {
        wchar_t status[128];
        std::swprintf(status, 128, L"已自动保存 · %zu 字%s",
                      curNote->content.size(),
                      curNote->tornOut ? L" · 已独立悬浮桌面" : L"");
        Gdiplus::SolidBrush tb(pal.textMuted);
        g.DrawString(status, static_cast<INT>(wcslen(status)), fontTiny_.get(),
                     Gdiplus::RectF(PAD_X + 4.0f, h - 24.0f, w - PAD_X * 2 - 4.0f, 18.0f), &sfLeftMid, &tb);
    } else if (!curNote && fontBody_) {
        Gdiplus::SolidBrush tb(pal.textMuted);
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        g.DrawString(L"点击右上角「+ 新建」开始记录随手笔记", 18, fontBody_.get(),
                     Gdiplus::RectF(PAD_X + 18.0f, HEADER_H + 70.0f, w - PAD_X * 2 - 36.0f, h - HEADER_H - 110.0f), &sf, &tb);
    }
}

LRESULT CALLBACK MainWindow::QuickEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<MainWindow*>(dwRefData);
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        if (self) self->addTodoFromQuickInput();
        return 0;
    }
    if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == L'\n')) {
        return 0; // Suppress default Windows beep on Enter in single-line EDIT
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MainWindow::InlineEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<MainWindow*>(dwRefData);
    if (msg == WM_KEYDOWN) {
        if (wParam == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
        if (wParam == VK_RETURN) {
            if (self) self->commitInlineEdit(true);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (self) self->commitInlineEdit(false);
            return 0;
        }
    } else if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == L'\n' || wParam == VK_ESCAPE)) {
        return 0; // Suppress default Windows beep on Enter/Esc
    } else if (msg == WM_KILLFOCUS) {
        if (self) self->commitInlineEdit(true);
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MainWindow::NoteEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* self = reinterpret_cast<MainWindow*>(dwRefData);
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
    (void)self;
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->handleMsg(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::handleMsg(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) return 0;
            break;

        case WM_NCHITTEST: {
            if (data_.config.dockSide != DockSide::None && !dockExpanded_) return HTCLIENT;
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT rc{};
            GetWindowRect(hwnd_, &rc);
            float scale = win_effects::getDpiScale(hwnd_);
            int b = static_cast<int>(6 * scale);
            bool l = pt.x < rc.left + b;
            bool r = pt.x >= rc.right - b;
            bool t = pt.y < rc.top + b;
            bool bm = pt.y >= rc.bottom - b;
            if (t && l) return HTTOPLEFT;
            if (t && r) return HTTOPRIGHT;
            if (bm && l) return HTBOTTOMLEFT;
            if (bm && r) return HTBOTTOMRIGHT;
            if (l) return HTLEFT;
            if (r) return HTRIGHT;
            if (t) return HTTOP;
            if (bm) return HTBOTTOM;
            return HTCLIENT;
        }

        case WM_SIZE:
            if (data_.config.dockSide == DockSide::None && !IsIconic(hwnd_)) {
                GetWindowRect(hwnd_, &data_.config.mainRect);
            }
            recomputeTodoLayout(true);
            layoutControls();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_EXITSIZEMOVE: {
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            RECT wa = getMonitorWorkArea();
            float scale = win_effects::getDpiScale(hwnd_);
            int snapDist = static_cast<int>(16 * scale);
            int undockDist = static_cast<int>(36 * scale);

            auto collapseFromCurrentPos = [&](DockSide side) {
                data_.config.dockSide = side;
                int w = std::max<int>(290, wr.right - wr.left);
                int h = std::max<int>(320, wr.bottom - wr.top);
                int marginPx = static_cast<int>(DOCK_EXPAND_MARGIN_PX * scale);
                int hiddenX = (side == DockSide::Left) ? (wa.left - w) : wa.right;
                int visibleX = (side == DockSide::Left) ? (wa.left + marginPx) : (wa.right - w - marginPx);
                int y = std::clamp<int>(wr.top, wa.top, std::max<int>(wa.top, wa.bottom - h));
                data_.config.mainRect = {visibleX, y, visibleX + w, y + h};

                float denom = static_cast<float>(visibleX - hiddenX);
                float curSlide = (std::fabs(denom) > 1.0f) ? anim::clamp01((wr.left - hiddenX) / denom) : 1.0f;
                dockSlide_.snap(curSlide);
                dockExpanded_ = false;
                manualDockAtTick_ = GetTickCount64();
                updateDockTarget();
            };

            if (data_.config.dockSide == DockSide::None) {
                data_.config.mainRect = wr;
                if (wr.left <= wa.left + snapDist) {
                    collapseFromCurrentPos(DockSide::Left);
                } else if (wr.right >= wa.right - snapDist) {
                    collapseFromCurrentPos(DockSide::Right);
                }
            } else {
                int w = wr.right - wr.left;
                int h = wr.bottom - wr.top;
                data_.config.mainRect = {wr.left, wr.top, wr.left + w, wr.top + h};
                if (data_.config.dockSide == DockSide::Left && wr.left > wa.left + undockDist) {
                    data_.config.dockSide = DockSide::None;
                    updateDockTarget();
                } else if (data_.config.dockSide == DockSide::Right && wr.right < wa.right - undockDist) {
                    data_.config.dockSide = DockSide::None;
                    updateDockTarget();
                } else {
                    collapseFromCurrentPos(data_.config.dockSide);
                }
            }
            layoutControls();
            scheduleSave();
            return 0;
        }

        case WM_WINDOWPOSCHANGING:
            if (!temporarilyRaised_) {
                win_effects::handleWindowPosChanging(hwnd_, reinterpret_cast<WINDOWPOS*>(lParam), data_.config.zOrder);
            }
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && temporarilyRaised_) {
                temporarilyRaised_ = false;
                win_effects::applyZOrderMode(hwnd_, data_.config.zOrder);
            }
            return 0;

        case WM_SETTINGCHANGE:
            if (data_.config.theme == ThemeMode::Auto) {
                refreshTheme(false);
            }
            return 0;

        case WM_DPICHANGED:
            refreshTheme(true);
            recomputeTodoLayout(true);
            layoutControls();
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

        case WM_CTLCOLOREDIT: {
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            if (ctrl == hQuickInput_ || ctrl == hInlineEdit_ || ctrl == hNoteEdit_) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, cardTextRgb_);
                SetBkColor(hdc, cardBgRgb_);
                return reinterpret_cast<LRESULT>(hCardBrush_);
            }
            break;
        }

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            if (data_.config.dockSide != DockSide::None && !dockExpanded_ &&
                (GetTickCount64() - manualDockAtTick_ >= 350)) {
                dockExpanded_ = true;
                updateDockTarget();
            }
            mouseLeftAtTick_ = 0;

            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClickTarget ht = hitTestPoint(pt);

            std::wstring newTodoHover;
            if (ht.kind == ClickTarget::TodoRow || ht.kind == ClickTarget::TodoCheck ||
                ht.kind == ClickTarget::TodoPin || ht.kind == ClickTarget::TodoBell || ht.kind == ClickTarget::TodoDelete) {
                newTodoHover = ht.id;
            }

            bool changed = (ht.kind != hoveredKind_ || ht.id != hoveredTargetId_ || newTodoHover != hoveredTodoId_);
            hoveredKind_ = ht.kind;
            hoveredTargetId_ = ht.id;
            hoveredTodoId_ = newTodoHover;

            for (auto& kv : todoVis_) {
                kv.second.hover.target = (kv.first == hoveredTodoId_) ? 1.0f : 0.0f;
            }
            if (changed) {
                updateTooltip(hoveredKind_, hoveredTargetId_);
                startAnimTimer();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            hoveredKind_ = ClickTarget::None;
            hoveredTargetId_.clear();
            hoveredTodoId_.clear();
            updateTooltip(ClickTarget::None, L"");
            for (auto& kv : todoVis_) kv.second.hover.target = 0.0f;
            startAnimTimer();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_MOUSEWHEEL: {
            if (activeTabKind() == TabKind::Todo) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                scrollOffset_.target = std::clamp(scrollOffset_.target - (delta / 120.0f) * 44.0f, 0.0f, maxScroll_);
                startAnimTimer();
                commitInlineEdit(true);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClickTarget ht = hitTestPoint(pt);

            if (ht.kind == ClickTarget::HeaderDrag) {
                ReleaseCapture();
                SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return 0;
            }
            if (ht.kind == ClickTarget::GroupTabBtn) {
                switchGroup(ht.id);
                return 0;
            }
            if (ht.kind == ClickTarget::DockBtn) {
                if (data_.config.dockSide != DockSide::None) {
                    setDockSide(DockSide::None);
                } else {
                    RECT wr{}, wa = getMonitorWorkArea();
                    GetWindowRect(hwnd_, &wr);
                    int midWin = (wr.left + wr.right) / 2;
                    int midMon = (wa.left + wa.right) / 2;
                    setDockSide(midWin < midMon ? DockSide::Left : DockSide::Right);
                }
                return 0;
            }
            if (ht.kind == ClickTarget::ZOrderBtn) {
                data_.config.zOrder = (data_.config.zOrder == ZOrderMode::AlwaysOnTop)
                    ? ZOrderMode::DesktopPinned
                    : ZOrderMode::AlwaysOnTop;
                win_effects::applyZOrderMode(hwnd_, data_.config.zOrder);
                if (hDockPill_) win_effects::applyZOrderMode(hDockPill_, data_.config.zOrder);
                updateTooltip(ht.kind, ht.id);
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                return 0;
            }
            if (ht.kind == ClickTarget::MenuBtn) {
                POINT sp = pt;
                ClientToScreen(hwnd_, &sp);
                openMainMenu(sp);
                return 0;
            }
            if (ht.kind == ClickTarget::CompletedHeader) {
                data_.config.completedCollapsed = !data_.config.completedCollapsed;
                recomputeTodoLayout(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                return 0;
            }
            if (ht.kind == ClickTarget::TodoCheck) {
                if (editingTodoId_ == ht.id) {
                    commitInlineEdit(true);
                }
                for (auto& t : data_.todos) {
                    if (t.id == ht.id) {
                        t.done = !t.done;
                        t.updatedAt = storage::nowEpochSec();
                        if (t.done) {
                            t.pinned = false;
                            t.hasReminder = false;
                            t.reminderEpochSec = 0;
                            t.reminderFired = false;
                            sound::playCompleteChime();
                        }
                        break;
                    }
                }
                recomputeTodoLayout(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                return 0;
            }
            if (ht.kind == ClickTarget::TodoPin) {
                for (auto& t : data_.todos) {
                    if (t.id == ht.id && !t.done) {
                        t.pinned = !t.pinned;
                        t.updatedAt = storage::nowEpochSec();
                        break;
                    }
                }
                recomputeTodoLayout(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                return 0;
            }
            if (ht.kind == ClickTarget::TodoBell) {
                for (auto& t : data_.todos) {
                    if (t.id == ht.id && !t.done) {
                        inModalMenu_ = true;
                        ReminderResult res = showReminderDialog(hwnd_, t.hasReminder, t.reminderEpochSec, isDark_);
                        inModalMenu_ = false;
                        if (res.accepted) {
                            if (res.cleared) {
                                t.hasReminder = false;
                                t.reminderEpochSec = 0;
                                t.reminderFired = false;
                            } else {
                                t.hasReminder = true;
                                t.reminderEpochSec = res.epochSec;
                                t.reminderFired = false;
                            }
                            t.updatedAt = storage::nowEpochSec();
                            recomputeTodoLayout(false);
                            InvalidateRect(hwnd_, nullptr, FALSE);
                            scheduleSave();
                        }
                        break;
                    }
                }
                return 0;
            }
            if (ht.kind == ClickTarget::TodoDelete) {
                if (editingTodoId_ == ht.id) {
                    commitInlineEdit(false);
                }
                data_.todos.erase(
                    std::remove_if(data_.todos.begin(), data_.todos.end(), [&](const TodoItem& t) { return t.id == ht.id; }),
                    data_.todos.end());
                todoVis_.erase(ht.id);
                recomputeTodoLayout(false);
                InvalidateRect(hwnd_, nullptr, FALSE);
                scheduleSave();
                return 0;
            }
            if (ht.kind == ClickTarget::NotePill) {
                selectNote(ht.id);
                return 0;
            }
            if (ht.kind == ClickTarget::NoteAddBtn) {
                createNewNote();
                return 0;
            }
            if (ht.kind == ClickTarget::NoteTearBtn) {
                if (!ht.id.empty()) tearOutNote(ht.id);
                return 0;
            }
            if (ht.kind == ClickTarget::NoteDelBtn) {
                if (!ht.id.empty()) deleteNote(ht.id);
                return 0;
            }
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClickTarget ht = hitTestPoint(pt);
            if (ht.kind == ClickTarget::TodoRow) {
                beginInlineEdit(ht.id);
                return 0;
            }
            break;
        }

        case WM_RBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ClickTarget ht = hitTestPoint(pt);
            POINT sp = pt;
            ClientToScreen(hwnd_, &sp);
            if (ht.kind == ClickTarget::GroupTabBtn) {
                openGroupContextMenu(ht.id, sp);
            } else {
                openMainMenu(sp);
            }
            return 0;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_NOTE_EDIT && HIWORD(wParam) == EN_CHANGE && !suppressNoteChange_) {
                if (NoteItem* n = activeNote()) {
                    int len = GetWindowTextLengthW(hNoteEdit_);
                    std::wstring txt(len + 1, L'\0');
                    GetWindowTextW(hNoteEdit_, &txt[0], len + 1);
                    txt.resize(len);
                    n->content = std::move(txt);
                    n->title = firstNonEmptyLine(n->content, L"新笔记");
                    n->updatedAt = storage::nowEpochSec();

                    for (auto& c : tornCards_) {
                        if (c && c->noteId() == n->id) c->syncTextFromModel();
                    }
                    InvalidateRect(hwnd_, nullptr, FALSE);
                    scheduleSave();
                }
            }
            break;

        case WM_TIMER:
            if (wParam == TIMER_ANIM) {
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
            if (wParam == TIMER_SAVE) {
                KillTimer(hwnd_, TIMER_SAVE);
                storage::saveData(data_);
                return 0;
            }
            if (wParam == TIMER_REMINDER) {
                checkReminders();
                return 0;
            }
            if (wParam == TIMER_DOCK_CHECK) {
                if (data_.config.dockSide != DockSide::None && dockExpanded_ && !inModalMenu_) {
                    HWND focus = GetFocus();
                    bool editing = (focus == hQuickInput_ || focus == hInlineEdit_ || focus == hNoteEdit_);
                    POINT cur{};
                    GetCursorPos(&cur);
                    RECT wr{};
                    GetWindowRect(hwnd_, &wr);
                    InflateRect(&wr, 8, 8);
                    RECT wa = getMonitorWorkArea();
                    if (data_.config.dockSide == DockSide::Left) wr.left = std::min(wr.left, wa.left);
                    if (data_.config.dockSide == DockSide::Right) wr.right = std::max(wr.right, wa.right);
                    if (!PtInRect(&wr, cur) && !editing) {
                        int64_t nowMs = GetTickCount64();
                        if (mouseLeftAtTick_ == 0) mouseLeftAtTick_ = nowMs;
                        else if (nowMs - mouseLeftAtTick_ >= 120) {
                            dockExpanded_ = false;
                            updateDockTarget();
                        }
                    } else {
                        mouseLeftAtTick_ = 0;
                    }
                }
                return 0;
            }
            break;

        case WM_APP + 50:
            tornCards_.erase(
                std::remove_if(tornCards_.begin(), tornCards_.end(),
                               [](const std::unique_ptr<NoteCardWindow>& c) { return !c || c->hwnd() == nullptr; }),
                tornCards_.end());
            return 0;

        case WM_APP + 51:
            reminderToasts_.erase(
                std::remove_if(reminderToasts_.begin(), reminderToasts_.end(),
                               [](const std::unique_ptr<ReminderToastWindow>& r) { return !r || r->hwnd() == nullptr; }),
                reminderToasts_.end());
            for (size_t i = 0; i < reminderToasts_.size(); ++i) {
                if (reminderToasts_[i]) {
                    reminderToasts_[i]->setSlotIndex(static_cast<int>(i));
                }
            }
            return 0;

        case WM_APP_WAKE_INSTANCE:
            wakeFromTray();
            return 0;

        case WM_QUERYENDSESSION:
            storage::saveData(data_);
            return TRUE;

        case WM_ENDSESSION:
            if (wParam) storage::saveData(data_);
            return 0;

        case WM_TRAY_CALLBACK: {
            UINT ev = LOWORD(lParam);
            if (ev == WM_LBUTTONUP || ev == NIN_SELECT || ev == NIN_KEYSELECT) {
                wakeFromTray();
            } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
                POINT pt{};
                GetCursorPos(&pt);
                openMainMenu(pt);
            }
            return 0;
        }

        case WM_DESTROY:
            stopAnimTimer();
            storage::saveData(data_);
            PostQuitMessage(0);
            return 0;
    }
    if (msgTaskbarCreated_ != 0 && msg == msgTaskbarCreated_) {
        tray_.recreate();
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}
