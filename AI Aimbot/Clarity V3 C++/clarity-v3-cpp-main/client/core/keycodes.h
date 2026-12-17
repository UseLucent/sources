#pragma once
// Port of the key-name plumbing (oracle main.py:1719-1808).
//
// The oracle's whole point here is to avoid the `keyboard` library's global low-level
// hook: names are mapped to virtual-key codes and polled with GetAsyncKeyState. The C++
// port keeps that and drops the library entirely, so no WH_KEYBOARD_LL hook is installed
// at all (see docs/REFERENCE_NOTES.md).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace clarity::core {

// oracle _VK_KEY_NAMES: canonical name -> virtual key. Lookup lowercases and trims,
// matching key_held()'s normalisation.
std::optional<int> vk_for_name(std::string_view name);

// raw table (name-sorted), for fixtures and the settings UI's key pickers.
// Owns its strings - do not downgrade to string_view without keeping the backing store alive.
const std::vector<std::pair<std::string, int>>& vk_table();

// oracle _MOUSE_HOTKEY_NAMES (side-button aliases included)
bool is_mouse_hotkey(std::string_view name);

// --- live state -------------------------------------------------------------
// GetAsyncKeyState based, one call per query. Names outside the table that are a single
// printable character fall back to VkKeyScanW, as the oracle does.
bool key_held(std::string_view name);
bool mouse_held(std::string_view button);

// oracle hotkey_held(): empty / "none" is never held; mouse names route to mouse_held
bool hotkey_held(std::string_view name);

}  // namespace clarity::core
