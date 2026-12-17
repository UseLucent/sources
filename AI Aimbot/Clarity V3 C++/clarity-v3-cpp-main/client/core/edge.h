#pragma once
// Rising-edge latch for hold-to-toggle keys (oracle main.py:2939-2955).
//
// The oracle keeps one bool per hotkey and fires only on the transition from released to
// held, so holding Insert does not strobe menu visibility. The latch is deliberately
// stateful and per-key; it never polls anything itself.

#include <cstddef>
#include <string_view>
#include <unordered_map>

namespace clarity::core {

class EdgeLatch {
public:
    // Returns true exactly once per press: on the first poll where `held` is true,
    // false on every poll while it stays held, and re-arms after it is released.
    bool pressed(std::string_view key, bool held) {
        auto& was = state_[std::string(key)];
        if (!held) {
            was = false;
            return false;
        }
        if (was) return false;
        was = true;
        return true;
    }

    void clear() { state_.clear(); }

private:
    std::unordered_map<std::string, bool> state_;
};

}  // namespace clarity::core
