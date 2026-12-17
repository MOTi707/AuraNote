#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

enum class ZOrderMode : int {
    DesktopPinned = 0, // Pinned to desktop background layer (HWND_BOTTOM, survives Win+D)
    AlwaysOnTop   = 2  // Pinned above all windows (HWND_TOPMOST)
};

enum class DockSide : int {
    None  = 0,
    Left  = 1,
    Right = 2
};

enum class ThemeMode : int {
    Auto  = 0,
    Light = 1,
    Dark  = 2
};

enum class AccentColor : int {
    Neutral    = 0,
    WarmYellow = 1,
    SkyBlue    = 2,
    MintGreen  = 3,
    RosePink   = 4
};

enum class TabKind : int {
    Todo = 0,
    Note = 1
};

struct GroupTab {
    std::wstring id;
    std::wstring name;
    TabKind kind = TabKind::Todo;
    AccentColor accent = AccentColor::Neutral;
};

struct TodoItem {
    std::wstring id;
    std::wstring groupId;
    std::wstring text;
    bool done = false;
    bool pinned = false;
    bool hasReminder = false;
    int64_t reminderEpochSec = 0;
    bool reminderFired = false;
    int64_t createdAt = 0;
    int64_t updatedAt = 0;
};

struct NoteItem {
    std::wstring id;
    std::wstring groupId;
    std::wstring title;
    std::wstring content;
    int64_t createdAt = 0;
    int64_t updatedAt = 0;
    bool tornOut = false;
    RECT tornRect{200, 180, 500, 480};
    AccentColor accent = AccentColor::WarmYellow;
    ZOrderMode tornZOrder = ZOrderMode::DesktopPinned;
};

struct AppConfig {
    ZOrderMode zOrder = ZOrderMode::DesktopPinned;
    ThemeMode theme = ThemeMode::Auto;
    bool autoStart = false;
    DockSide dockSide = DockSide::None;
    RECT mainRect{80, 110, 420, 620};
    std::wstring activeGroupId = L"todos";
    std::wstring activeNoteId;
    bool completedCollapsed = false;
};

struct AppData {
    AppConfig config;
    std::vector<GroupTab> groups;
    std::vector<TodoItem> todos;
    std::vector<NoteItem> notes;
};
