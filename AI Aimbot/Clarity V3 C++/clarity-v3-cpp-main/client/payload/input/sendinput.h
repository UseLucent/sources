#pragma once
// Port of SendInputBackend (oracle main.py:371-401).
//
// Parity quirks that are deliberate, not accidents:
//   * move(0, 0) sends nothing at all (:377-378)
//   * the INPUT buffer is reused and its dx/dy are NOT reset by click(), so a click
//     issued after a move carries that move's residual dx/dy with the button flags
//     (:385-395) - the oracle behaves exactly this way
//   * unknown button names send nothing (:389-391)
//   * is_available() is unconditionally true (:400-401)
//
// The SendInput call sits behind a seam so tests can assert the exact bytes.

#include "payload/input/backend.h"

#include <windows.h>

#include <functional>

namespace clarity::payload::input {

class SendInputBackend final : public InputBackend {
public:
    // matches the user32 signature
    using SendFn = std::function<UINT(UINT, LPINPUT, int)>;

    explicit SendInputBackend(SendFn send = nullptr);

    void move(int dx, int dy) override;
    void click(std::string_view button) override;
    void reset() override;
    bool is_available() override { return true; }

private:
    INPUT buf_{};       // oracle self._buf
    SendFn send_;
    int size_ = sizeof(INPUT);
};

}  // namespace clarity::payload::input
