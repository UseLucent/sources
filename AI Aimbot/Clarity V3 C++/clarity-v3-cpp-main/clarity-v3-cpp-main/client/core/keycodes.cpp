#include "core/keycodes.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace clarity::core {
namespace {

std::string normalise(std::string_view name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == ' ' || c == '\t') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

// exact transcription of the oracle table, including the generated f1..f12 / digits /
// letters ranges (oracle main.py:1731-1744)
const std::unordered_map<std::string, int>& table_map() {
    static const std::unordered_map<std::string, int> table = [] {
        std::unordered_map<std::string, int> t = {
            {"caps lock", 0x14}, {"capslock", 0x14},
            {"shift", 0x10}, {"left shift", 0xA0}, {"right shift", 0xA1},
            {"lshift", 0xA0}, {"rshift", 0xA1},
            {"ctrl", 0x11}, {"control", 0x11}, {"left ctrl", 0xA2}, {"right ctrl", 0xA3},
            {"alt", 0x12}, {"left alt", 0xA4}, {"right alt", 0xA5},
            {"space", 0x20}, {"tab", 0x09}, {"enter", 0x0D}, {"return", 0x0D},
            {"escape", 0x1B}, {"esc", 0x1B}, {"backspace", 0x08},
            {"insert", 0x2D}, {"delete", 0x2E}, {"home", 0x24}, {"end", 0x23},
            {"page up", 0x21}, {"page down", 0x22},
            {"up", 0x26}, {"down", 0x28}, {"left", 0x25}, {"right", 0x27},
        };
        for (int i = 1; i <= 12; ++i) t["f" + std::to_string(i)] = 0x6F + i;
        for (int d = 0; d <= 9; ++d) t[std::to_string(d)] = 0x30 + d;
        for (char c = 'a'; c <= 'z'; ++c) t[std::string(1, c)] = c - 32;
        return t;
    }();
    return table;
}

const std::unordered_set<std::string>& mouse_names() {
    static const std::unordered_set<std::string> names = {
        "left", "right", "middle", "leftmouse", "rightmouse", "middlemouse",
        "mouse1", "mouse2", "mouse3", "mouse4", "mouse5",
        "xbutton1", "xbutton2", "x1", "x2",
    };
    return names;
}

// oracle mouse_held(): name -> VK, mouse4/5 map to XBUTTON1/2
std::optional<int> mouse_vk(std::string_view button) {
    const std::string b = normalise(button);
    static const std::unordered_map<std::string, int> m = {
        {"left", VK_LBUTTON}, {"leftmouse", VK_LBUTTON}, {"mouse1", VK_LBUTTON},
        {"right", VK_RBUTTON}, {"rightmouse", VK_RBUTTON}, {"mouse2", VK_RBUTTON},
        {"middle", VK_MBUTTON}, {"middlemouse", VK_MBUTTON}, {"mouse3", VK_MBUTTON},
        {"mouse4", VK_XBUTTON1}, {"xbutton1", VK_XBUTTON1}, {"x1", VK_XBUTTON1},
        {"mouse5", VK_XBUTTON2}, {"xbutton2", VK_XBUTTON2}, {"x2", VK_XBUTTON2},
    };
    const auto it = m.find(b);
    if (it == m.end()) return std::nullopt;
    return it->second;
}

bool async_key_down(int vk) {
    return (::GetAsyncKeyState(vk) & 0x8000) != 0;
}

}  // namespace

const std::vector<std::pair<std::string, int>>& vk_table() {
    // Owned strings: an earlier version returned string_views into a local vector that
    // died when the initialiser returned, which silently produced garbage names.
    static const std::vector<std::pair<std::string, int>> ordered = [] {
        std::vector<std::pair<std::string, int>> v(table_map().begin(), table_map().end());
        std::sort(v.begin(), v.end());
        return v;
    }();
    return ordered;
}

std::optional<int> vk_for_name(std::string_view name) {
    // oracle lowercases and strips whitespace before the lookup
    std::string key;
    key.reserve(name.size());
    for (char c : name) {
        if (c == ' ' || c == '\t') continue;
        key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    // the table has multi-word entries like "caps lock" - try the stripped form first,
    // then the plain lowercased form so both spellings work
    if (const auto it = table_map().find(key); it != table_map().end()) return it->second;
    std::string lower;
    lower.reserve(name.size());
    for (char c : name) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (const auto it = table_map().find(lower); it != table_map().end()) return it->second;
    return std::nullopt;
}

bool is_mouse_hotkey(std::string_view name) {
    return mouse_names().count(normalise(name)) > 0;
}

bool key_held(std::string_view name) {
    if (const auto vk = vk_for_name(name)) return async_key_down(*vk);

    // oracle: a single character we have no VK for is asked of Windows
    if (name.size() == 1) {
        const SHORT scanned = ::VkKeyScanA(static_cast<char>(name[0]));
        if (scanned != -1) {
            const int vk = scanned & 0xFF;
            if (vk != 0xFF) return async_key_down(vk);
        }
    }
    return false;
}

bool mouse_held(std::string_view button) {
    const auto vk = mouse_vk(button);
    return vk.has_value() && async_key_down(*vk);
}

bool hotkey_held(std::string_view name) {
    // oracle: empty or "none" is never held
    if (name.empty()) return false;
    std::string n(name);
    std::string lowered;
    for (char c : n) lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (lowered == "none") return false;

    if (is_mouse_hotkey(name)) return mouse_held(name);
    return key_held(name);
}

}  // namespace clarity::core
