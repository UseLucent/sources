#include "payload/input/sendinput.h"

namespace clarity::payload::input {

SendInputBackend::SendInputBackend(SendFn send)
    : send_(send ? std::move(send)
                 : SendFn([](UINT n, LPINPUT in, int size) {
                       return ::SendInput(n, in, size);
                   })) {
    // oracle __init__ (:373-374): type is INPUT_MOUSE and the move flag is preset
    buf_.type = INPUT_MOUSE;
    buf_.mi.dwFlags = MOUSEEVENTF_MOVE;
}

void SendInputBackend::move(int dx, int dy) {
    if (dx == 0 && dy == 0) return;              // oracle :377-378
    buf_.mi.dx = dx;
    buf_.mi.dy = dy;
    buf_.mi.dwFlags = MOUSEEVENTF_MOVE;
    send_(1, &buf_, size_);
}

void SendInputBackend::click(std::string_view button) {
    DWORD down = 0;
    DWORD up = 0;
    if (button == "left") {
        down = MOUSEEVENTF_LEFTDOWN;
        up = MOUSEEVENTF_LEFTUP;
    } else if (button == "right") {
        down = MOUSEEVENTF_RIGHTDOWN;
        up = MOUSEEVENTF_RIGHTUP;
    } else {
        return;                                   // oracle :389-391
    }
    // dx/dy deliberately left as-is: the oracle does not clear them either
    buf_.mi.dwFlags = down;
    send_(1, &buf_, size_);
    buf_.mi.dwFlags = up;
    send_(1, &buf_, size_);
}

// oracle reset (:397-398) - nothing held, nothing to release
void SendInputBackend::reset() {}

}  // namespace clarity::payload::input
