#pragma once
#include "types.hpp"
#include <windows.h>

namespace win_effects {

bool isSystemDarkMode();
bool resolveIsDark(ThemeMode mode);

// Applies Win11 rounded corners + frosted Acrylic glass backdrop (with Win10 fallback)
void applyFrostedGlass(HWND hwnd, bool dark);

// Applies Z-order mode (DesktopPinned / AlwaysOnTop)
void applyZOrderMode(HWND hwnd, ZOrderMode mode);

// Call inside WM_WINDOWPOSCHANGING to maintain DesktopPinned / AlwaysOnTop z-order
void handleWindowPosChanging(HWND hwnd, WINDOWPOS* pos, ZOrderMode mode);

// Checks whether Windows system notifications / toasts are enabled (false if turned off or in quiet mode)
bool areSystemNotificationsEnabled();

// Disables DWM open/close window transition animations (prevents OS fade lag on dock transitions)
void disableWindowTransitions(HWND hwnd);

// DPI scaling helper
float getDpiScale(HWND hwnd);

// Fixes GDI EDIT alpha=0 bleed on DwmExtendFrameIntoClientArea glass windows
void attachOpaqueEditSubclass(HWND hEdit);

} // namespace win_effects
