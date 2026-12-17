#pragma once
// Streamproof: hide a window from screen capture (oracle main_newgui.py:2446-2457).
//
// WDA_EXCLUDEFROMCAPTURE needs Windows 10 2004+; older systems silently keep the window
// visible, which is the same behaviour as the oracle (it swallows the failure).

#include <windows.h>

namespace clarity::core {

inline constexpr DWORD kExcludeFromCapture = 0x00000011;
inline constexpr DWORD kAffinityNone = 0x00000000;

// Returns false when the call fails (unsupported OS, invalid window).
bool set_capture_exclusion(HWND window, bool excluded);

}  // namespace clarity::core
