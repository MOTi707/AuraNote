#include "storage.hpp"
#include "json.hpp"
#include <shlobj.h>
#include <objbase.h>
#include <ctime>
#include <cstdio>

namespace storage {

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

int64_t nowEpochSec() {
    return static_cast<int64_t>(std::time(nullptr));
}

std::wstring generateId() {
    GUID g{};
    if (SUCCEEDED(CoCreateGuid(&g))) {
        wchar_t buf[40];
        std::swprintf(buf, 40, L"%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x",
                      g.Data1, g.Data2, g.Data3,
                      g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
                      g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
        return buf;
    }
    static uint64_t seq = 1;
    wchar_t buf[64];
    std::swprintf(buf, 64, L"id_%lld_%llu", static_cast<long long>(nowEpochSec()), static_cast<unsigned long long>(seq++));
    return buf;
}

std::wstring getDataDir() {
    PWSTR appData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
        dir = appData;
        CoTaskMemFree(appData);
    } else {
        wchar_t buf[MAX_PATH]{};
        GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
        dir = buf;
    }
    if (!dir.empty() && dir.back() != L'\\') dir.push_back(L'\\');
    dir += L"AuraNote";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring getDataFilePath() {
    return getDataDir() + L"\\data.json";
}

static void seedDefaults(AppData& data) {
    int64_t now = nowEpochSec();

    data.config = AppConfig{};
    data.config.autoStart = isAutoStartEnabled();
    data.config.mainRect = {80, 100, 420, 620};
    data.config.activeGroupId = L"todos";

    data.groups = {
        {L"todos", L"待办事项", TabKind::Todo, AccentColor::SkyBlue},
        {L"notes", L"随手笔记", TabKind::Note, AccentColor::WarmYellow}
    };

    data.todos = {
        {generateId(), L"todos", L"双击任意待办可以直接修改内容", false, true, false, 0, false, now - 120, now - 120},
        {generateId(), L"todos", L"拖动窗口到屏幕左/右边缘可自动吸附隐藏", false, false, false, 0, false, now - 60, now - 60},
        {generateId(), L"todos", L"点击右上角图钉可切换“贴合桌面 / 置顶”", false, false, false, 0, false, now - 30, now - 30},
        {generateId(), L"todos", L"勾选完成的事项会自动收纳到底部", true, false, false, 0, false, now - 200, now - 10}
    };

    std::wstring n1 = generateId();
    std::wstring n2 = generateId();
    data.notes = {
        {n1, L"notes", L"欢迎使用 AuraNote", L"欢迎使用 AuraNote\r\n\r\n这里是极简纯文本速记区，输入内容会自动保存至 %AppData%\\AuraNote\\data.json。\r\n\r\n• 点击上方「撕出便签」可把当前笔记单独悬浮在桌面。\r\n• 拖靠屏幕左/右边缘即可吸附隐藏，鼠标移入滑出。", now - 100, now - 100, false, {480, 120, 780, 400}, AccentColor::WarmYellow, ZOrderMode::DesktopPinned},
        {n2, L"notes", L"临时草稿", L"临时草稿\r\n\r\n记录灵感、电话号码或会议要点...", now - 50, now - 50, false, {520, 160, 820, 440}, AccentColor::MintGreen, ZOrderMode::DesktopPinned}
    };
    data.config.activeNoteId = n1;
}

static json::Value rectToJson(const RECT& r) {
    json::Value v = json::Value::makeObject();
    v.set("left", json::Value::makeInt(r.left));
    v.set("top", json::Value::makeInt(r.top));
    v.set("right", json::Value::makeInt(r.right));
    v.set("bottom", json::Value::makeInt(r.bottom));
    return v;
}

static RECT jsonToRect(const json::Value* v, RECT def) {
    if (!v || v->type != json::Type::Object) return def;
    RECT r = def;
    r.left = static_cast<LONG>(v->getInt("left", def.left));
    r.top = static_cast<LONG>(v->getInt("top", def.top));
    r.right = static_cast<LONG>(v->getInt("right", def.right));
    r.bottom = static_cast<LONG>(v->getInt("bottom", def.bottom));
    if (r.right - r.left < 240) r.right = r.left + 320;
    if (r.bottom - r.top < 200) r.bottom = r.top + 420;
    return r;
}

bool loadData(AppData& data) {
    std::wstring path = getDataFilePath();
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        seedDefaults(data);
        saveData(data);
        return true;
    }

    LARGE_INTEGER sz{};
    GetFileSizeEx(hFile, &sz);
    std::string raw;
    if (sz.QuadPart > 0 && sz.QuadPart < 32 * 1024 * 1024) {
        raw.resize(static_cast<size_t>(sz.QuadPart));
        DWORD read = 0;
        ReadFile(hFile, &raw[0], static_cast<DWORD>(sz.QuadPart), &read, nullptr);
        raw.resize(read);
    }
    CloseHandle(hFile);

    json::Value root;
    if (!json::parse(raw, root) || root.type != json::Type::Object) {
        seedDefaults(data);
        return false;
    }

    data = AppData{};
    if (auto* cfg = root.get("config")) {
        int z = cfg->getInt("zOrder", 0);
        data.config.zOrder = (z == static_cast<int>(ZOrderMode::AlwaysOnTop))
            ? ZOrderMode::AlwaysOnTop
            : ZOrderMode::DesktopPinned;
        data.config.theme = static_cast<ThemeMode>(cfg->getInt("theme", 0));
        data.config.autoStart = isAutoStartEnabled();
        data.config.dockSide = static_cast<DockSide>(cfg->getInt("dockSide", 0));
        data.config.mainRect = jsonToRect(cfg->get("mainRect"), {80, 100, 420, 620});
        data.config.activeGroupId = utf8ToWide(cfg->getString("activeGroupId", "todos"));
        data.config.activeNoteId = utf8ToWide(cfg->getString("activeNoteId", ""));
        data.config.completedCollapsed = cfg->getBool("completedCollapsed", false);
    }

    if (auto* groups = root.get("groups"); groups && groups->type == json::Type::Array) {
        for (const auto& g : groups->arrVal) {
            GroupTab gt;
            gt.id = utf8ToWide(g.getString("id"));
            gt.name = utf8ToWide(g.getString("name"));
            gt.kind = static_cast<TabKind>(g.getInt("kind", 0));
            gt.accent = static_cast<AccentColor>(g.getInt("accent", 0));
            if (!gt.id.empty()) data.groups.push_back(std::move(gt));
        }
    }
    if (data.groups.empty()) {
        data.groups = {
            {L"todos", L"待办事项", TabKind::Todo, AccentColor::SkyBlue},
            {L"notes", L"随手笔记", TabKind::Note, AccentColor::WarmYellow}
        };
    }

    if (auto* todos = root.get("todos"); todos && todos->type == json::Type::Array) {
        for (const auto& t : todos->arrVal) {
            TodoItem item;
            item.id = utf8ToWide(t.getString("id"));
            item.groupId = utf8ToWide(t.getString("groupId", "todos"));
            item.text = utf8ToWide(t.getString("text"));
            item.done = t.getBool("done", false);
            item.pinned = t.getBool("pinned", false);
            item.hasReminder = t.getBool("hasReminder", false);
            item.reminderEpochSec = t.getInt("reminderEpochSec", 0);
            item.reminderFired = t.getBool("reminderFired", false);
            item.createdAt = t.getInt("createdAt", 0);
            item.updatedAt = t.getInt("updatedAt", 0);
            if (!item.id.empty()) data.todos.push_back(std::move(item));
        }
    }

    if (auto* notes = root.get("notes"); notes && notes->type == json::Type::Array) {
        for (const auto& n : notes->arrVal) {
            NoteItem note;
            note.id = utf8ToWide(n.getString("id"));
            note.groupId = utf8ToWide(n.getString("groupId", "notes"));
            note.title = utf8ToWide(n.getString("title"));
            note.content = utf8ToWide(n.getString("content"));
            note.createdAt = n.getInt("createdAt", 0);
            note.updatedAt = n.getInt("updatedAt", 0);
            note.tornOut = n.getBool("tornOut", false);
            note.tornRect = jsonToRect(n.get("tornRect"), {480, 120, 780, 400});
            note.accent = static_cast<AccentColor>(n.getInt("accent", 1));
            int tz = n.getInt("tornZOrder", 0);
            note.tornZOrder = (tz == static_cast<int>(ZOrderMode::AlwaysOnTop))
                ? ZOrderMode::AlwaysOnTop
                : ZOrderMode::DesktopPinned;
            if (!note.id.empty()) data.notes.push_back(std::move(note));
        }
    }

    return true;
}

bool saveData(const AppData& data) {
    json::Value root = json::Value::makeObject();

    json::Value cfg = json::Value::makeObject();
    cfg.set("zOrder", json::Value::makeInt(static_cast<int>(data.config.zOrder)));
    cfg.set("theme", json::Value::makeInt(static_cast<int>(data.config.theme)));
    cfg.set("dockSide", json::Value::makeInt(static_cast<int>(data.config.dockSide)));
    cfg.set("mainRect", rectToJson(data.config.mainRect));
    cfg.set("activeGroupId", json::Value::makeString(wideToUtf8(data.config.activeGroupId)));
    cfg.set("activeNoteId", json::Value::makeString(wideToUtf8(data.config.activeNoteId)));
    cfg.set("completedCollapsed", json::Value::makeBool(data.config.completedCollapsed));
    root.set("config", std::move(cfg));

    json::Value groups = json::Value::makeArray();
    for (const auto& g : data.groups) {
        json::Value gv = json::Value::makeObject();
        gv.set("id", json::Value::makeString(wideToUtf8(g.id)));
        gv.set("name", json::Value::makeString(wideToUtf8(g.name)));
        gv.set("kind", json::Value::makeInt(static_cast<int>(g.kind)));
        gv.set("accent", json::Value::makeInt(static_cast<int>(g.accent)));
        groups.push(std::move(gv));
    }
    root.set("groups", std::move(groups));

    json::Value todos = json::Value::makeArray();
    for (const auto& t : data.todos) {
        json::Value tv = json::Value::makeObject();
        tv.set("id", json::Value::makeString(wideToUtf8(t.id)));
        tv.set("groupId", json::Value::makeString(wideToUtf8(t.groupId)));
        tv.set("text", json::Value::makeString(wideToUtf8(t.text)));
        tv.set("done", json::Value::makeBool(t.done));
        tv.set("pinned", json::Value::makeBool(t.pinned));
        tv.set("hasReminder", json::Value::makeBool(t.hasReminder));
        tv.set("reminderEpochSec", json::Value::makeInt(t.reminderEpochSec));
        tv.set("reminderFired", json::Value::makeBool(t.reminderFired));
        tv.set("createdAt", json::Value::makeInt(t.createdAt));
        tv.set("updatedAt", json::Value::makeInt(t.updatedAt));
        todos.push(std::move(tv));
    }
    root.set("todos", std::move(todos));

    json::Value notes = json::Value::makeArray();
    for (const auto& n : data.notes) {
        json::Value nv = json::Value::makeObject();
        nv.set("id", json::Value::makeString(wideToUtf8(n.id)));
        nv.set("groupId", json::Value::makeString(wideToUtf8(n.groupId)));
        nv.set("title", json::Value::makeString(wideToUtf8(n.title)));
        nv.set("content", json::Value::makeString(wideToUtf8(n.content)));
        nv.set("createdAt", json::Value::makeInt(n.createdAt));
        nv.set("updatedAt", json::Value::makeInt(n.updatedAt));
        nv.set("tornOut", json::Value::makeBool(n.tornOut));
        nv.set("tornRect", rectToJson(n.tornRect));
        nv.set("accent", json::Value::makeInt(static_cast<int>(n.accent)));
        nv.set("tornZOrder", json::Value::makeInt(static_cast<int>(n.tornZOrder)));
        notes.push(std::move(nv));
    }
    root.set("notes", std::move(notes));

    std::string content = json::dump(root);
    std::wstring path = getDataFilePath();
    std::wstring tmpPath = path + L".tmp";

    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(hFile);
    if (!ok || written != content.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

static const wchar_t* kRunRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kRunValueName = L"AuraNote";

bool isAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return false;
    DWORD type = 0;
    DWORD cb = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &cb);
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && cb > 2;
}

bool setAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
        return false;
    LONG res = ERROR_SUCCESS;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring cmd = L"\"";
        cmd += exePath;
        cmd += L"\" --autostart";
        res = RegSetValueExW(hKey, kRunValueName, 0, REG_SZ,
                             reinterpret_cast<const BYTE*>(cmd.c_str()),
                             static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        res = RegDeleteValueW(hKey, kRunValueName);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

} // namespace storage
