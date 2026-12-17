#pragma once
// Port of _hex_to_bgr (oracle main.py:1618-1625).
//
// Ordering note: the python returns (b, g, r) because the consumer is OpenCV. The C++
// keeps the same ordering so upstream colour plumbing stays byte-comparable, even though
// the Qt overlay will want rgb() later.

#include <array>
#include <cstdint>
#include <string_view>

namespace clarity::core {

using Bgr = std::array<std::uint8_t, 3>;

// oracle default: (232, 0, 107) - the fallback for anything unparseable
inline constexpr Bgr DEFAULT_BGR{232, 0, 107};

// Invalid input yields `fallback` and never throws (oracle wraps everything in try/except).
Bgr hex_to_bgr(std::string_view value, Bgr fallback = DEFAULT_BGR);

// python int(text, 16): strips surrounding whitespace, allows a sign and a 0x prefix,
// tolerates underscores between digits. Returns nullopt when it is not a valid hex int.
bool parse_hex_int(std::string_view text, int& out);

}  // namespace clarity::core
