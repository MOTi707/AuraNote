#pragma once
#include "types.hpp"
#include "anim.hpp"
#include "theme.hpp"
#include "gfx.hpp"
#include "tray.hpp"
#include "note_card_window.hpp"
#include "reminder_toast.hpp"
#include <windows.h>
#include <gdiplus.h>
#include <memory>
#include <unordered_map>
#include <vector>

constexpr UINT WM_APP_WAKE_INSTANCE = WM_APP + 52;

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool init(bool startedWithAutostart);
    int runMessageLoop();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK DockPillWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK QuickEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK InlineEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK NoteEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    LRESULT handleMsg(UINT msg, WPARAM wParam, LPARAM lParam);

    void createChildControls();
    void ensureResources();
    void discardResources();
    void refreshTheme(bool force = false);
    void updateEditBrushes();

    // Layout & rendering
    void layoutControls();
    void render(HDC paintDc);
    void renderHeader(Gdiplus::Graphics& g, const theme::Palette& pal, float w);
    void renderTodoView(Gdiplus::Graphics& g, const theme::Palette& pal, float w, float h);
    void renderNoteView(Gdiplus::Graphics& g, const theme::Palette& pal, float w, float h);
    float measureTextHeight(const std::wstring& txt, float maxW, float* outLineW = nullptr);

    // Animations
    void startAnimTimer();
    void stopAnimTimer();
    void stepAnimations(float dt);
    void updateTabTarget();
    void recomputeTodoLayout(bool snap = false);

    // Docking
    void applyDockPositionImmediate();
    void updateDockTarget();
    void setDockSide(DockSide side);
    void createDockPillWindow();
    void updateDockPillVisual();
    void showDockPill();
    void hideDockPill();
    void expandFromDockPill();
    RECT getMonitorWorkArea() const;
    void showBuiltInReminderToast(const TodoItem& t);

    // Actions
    TabKind activeTabKind() const;
    GroupTab* activeGroup();
    const GroupTab* activeGroup() const;
    NoteItem* activeNote();
    void switchGroup(const std::wstring& groupId);
    void addTodoFromQuickInput();
    void beginInlineEdit(const std::wstring& todoId);
    void commitInlineEdit(bool save);
    void createNewNote();
    void selectNote(const std::wstring& noteId);
    void deleteNote(const std::wstring& noteId);
    void tearOutNote(const std::wstring& noteId);
    void syncNoteEditorFromModel();
    void openMainMenu(POINT screenPt);
    void openGroupContextMenu(const std::wstring& groupId, POINT screenPt);
    void scheduleSave();
    void checkReminders();
    void wakeFromTray();

    struct ClickTarget {
        enum Kind {
            None, GroupTabBtn, AddGroupBtn,
            DockBtn, ZOrderBtn, MenuBtn,
            TodoCheck, TodoRow, TodoPin, TodoBell, TodoDelete, CompletedHeader,
            NotePill, NoteAddBtn, NoteTearBtn, NoteDelBtn,
            HeaderDrag
        } kind = None;
        std::wstring id;
        int index = -1;
        gfx::RectF rect{};
    };
    std::vector<ClickTarget> hitTargets_;
    ClickTarget hitTestPoint(POINT pt) const;
    void updateTooltip(ClickTarget::Kind kind, const std::wstring& id);

    // State
    AppData data_;
    bool isDark_ = false;
    bool visible_ = true;

    HWND hwnd_ = nullptr;
    HWND hDockPill_ = nullptr;
    HWND hQuickInput_ = nullptr;
    HWND hInlineEdit_ = nullptr;
    HWND hNoteEdit_ = nullptr;
    HWND hTooltip_ = nullptr;
    std::wstring lastTooltipText_;

    HFONT hFontRegular_ = nullptr;
    HFONT hFontSmall_ = nullptr;
    HBRUSH hCardBrush_ = nullptr;
    COLORREF cardBgRgb_ = RGB(255, 255, 255);
    COLORREF cardTextRgb_ = RGB(28, 28, 30);

    gfx::DibSurface surface_;
    std::unique_ptr<Gdiplus::Font> fontTitle_;
    std::unique_ptr<Gdiplus::Font> fontBody_;
    std::unique_ptr<Gdiplus::Font> fontSmall_;
    std::unique_ptr<Gdiplus::Font> fontTiny_;
    float singleLineH_ = 18.0f;

    // Animations
    bool animTimerRunning_ = false;
    LARGE_INTEGER lastTick_{};

    anim::SpringFloat tabThumbX_{17.0f, 17.0f, 0.0f, 480.0f, 34.0f};
    anim::SpringFloat tabThumbW_{72.0f, 72.0f, 0.0f, 480.0f, 34.0f};
    anim::SpringFloat scrollOffset_{0.0f, 0.0f, 0.0f, 420.0f, 34.0f};
    float maxScroll_ = 0.0f;

    // Docking animation: 0 = tucked into edge blue pill, 1 = slid open
    anim::SmoothFloat dockSlide_{1.0f, 1.0f, 28.0f};
    bool dockExpanded_ = true;
    bool pillHoverTracking_ = false;
    int64_t mouseLeftAtTick_ = 0;
    int64_t manualDockAtTick_ = 0;

    struct TodoVisual {
        anim::SpringFloat y{0.0f, 0.0f, 0.0f, 460.0f, 34.0f};
        anim::SpringFloat height{42.0f, 42.0f, 0.0f, 460.0f, 34.0f};
        anim::SmoothFloat check{0.0f, 0.0f, 18.0f};
        anim::SmoothFloat hover{0.0f, 0.0f, 18.0f};
        float textH = 18.0f;
        bool initialized = false;
    };
    std::unordered_map<std::wstring, TodoVisual> todoVis_;

    struct ComputedTodoRow {
        std::wstring id;
        float y = 0.0f;
        float height = 42.0f;
        bool isCompletedHeader = false;
        int completedCount = 0;
    };
    std::vector<ComputedTodoRow> todoRows_;

    std::wstring editingTodoId_;
    gfx::RectF editingTodoRect_{};
    std::wstring hoveredTodoId_;
    ClickTarget::Kind hoveredKind_ = ClickTarget::None;
    std::wstring hoveredTargetId_;
    bool trackingMouse_ = false;
    bool suppressNoteChange_ = false;
    bool inModalMenu_ = false;
    bool temporarilyRaised_ = false;
    UINT msgTaskbarCreated_ = 0;

    TrayIcon tray_;
    std::vector<std::unique_ptr<NoteCardWindow>> tornCards_;
    std::vector<std::unique_ptr<ReminderToastWindow>> reminderToasts_;
};
