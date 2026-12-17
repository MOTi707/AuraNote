#pragma once
#include <windows.h>
#include <cstdint>

struct ReminderResult {
    bool accepted = false;
    bool cleared = false;
    int64_t epochSec = 0;
};

// Opens a clean modal reminder time picker anchored near the parent window
ReminderResult showReminderDialog(HWND parent, bool hasExisting, int64_t existingEpochSec, bool dark);
