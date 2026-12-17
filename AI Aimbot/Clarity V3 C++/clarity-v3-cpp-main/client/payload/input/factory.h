#pragma once
// Port of create_input_backend (oracle main.py:1128-1142) with the V2.2 change that makes
// "rp2040" the raw-HID backend instead of a serial one.
//
// Unknown names fall back to SendInput, exactly like the oracle's BACKENDS.get() miss. The
// availability check and the second fallback stay in the runtime (oracle :2287-2290), not
// here, so this stays cheap to construct in tests.

#include "payload/input/backend.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace clarity::core {
struct Config;
}

namespace clarity::payload::input {

using LogFn = std::function<void(const std::string&)>;

std::unique_ptr<InputBackend> create_input_backend(std::string_view name,
                                                   const clarity::core::Config& cfg,
                                                   LogFn log = {});

}  // namespace clarity::payload::input
