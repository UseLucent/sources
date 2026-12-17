#pragma once
// Console / DXGI plumbing shared by loader and payload (PARITY row E1).
//
// This file is the C++ home of oracle main.py:48-133. `_console_alert` is ported here
// now (the capture fallback needs it); `_pick_dml_adapter` joins it in C3 together
// with Inference, which is its only consumer.

#include <string>
#include <vector>

namespace clarity::core {

// Port of _console_alert (oracle main.py:48-77). Pops a real console window with a
// warning even in the windowed ship build, where there is normally no console at all.
// Used for performance-critical fallbacks the user must not miss. Never throws: the
// oracle swallows everything, and so must we - an alert may not take the app down.
void console_alert(const std::string& title, const std::vector<std::string>& lines);

// Port of _pick_dml_adapter (oracle main.py:80-133): the DXGI adapter with the most
// dedicated VRAM, skipping software renderers (Microsoft Basic Render Driver).
// onnxruntime's DML device_id *is* the DXGI adapter ordinal, so the index maps 1:1.
// Falls back to {0, "default"} when enumeration fails.
struct AdapterPick {
    int index = 0;
    std::string name = "default";
};

AdapterPick pick_dml_adapter();

}  // namespace clarity::core
