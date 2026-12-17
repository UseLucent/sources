#pragma once
// Port of the InputBackend ABC (oracle main.py:325-341).
//
// All backends share this surface. `move` takes already-rounded integers: the runtime
// rounds before calling (oracle main.py:2412), so the backends do not re-round.

#include <string_view>

namespace clarity::payload::input {

class InputBackend {
public:
    virtual ~InputBackend() = default;

    // Relative cursor delta in pixels.
    virtual void move(int dx, int dy) = 0;

    // "left" or "right"; anything else is a no-op (oracle :385-391).
    virtual void click(std::string_view button) = 0;

    // Drop any held state / close the transport.
    virtual void reset() = 0;

    // False when the selected backend could not be brought up; the runtime then falls
    // back to SendInput (oracle main.py:2288-2290).
    virtual bool is_available() = 0;
};

}  // namespace clarity::payload::input
