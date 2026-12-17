#include "core/colour.h"

#include <cctype>
#include <cstddef>
#include <string>

namespace clarity::core {
namespace {

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// python str.lstrip('#') removes *all* leading hashes
std::string lstrip_hash(std::string_view value) {
    std::size_t i = 0;
    while (i < value.size() && value[i] == '#') ++i;
    return std::string(value.substr(i));
}

}  // namespace

bool parse_hex_int(std::string_view text, int& out) {
    // python's int() tolerates surrounding whitespace
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_space(text[begin])) ++begin;
    while (end > begin && is_space(text[end - 1])) --end;
    if (begin == end) return false;

    bool negative = false;
    if (text[begin] == '+' || text[begin] == '-') {
        negative = text[begin] == '-';
        ++begin;
    }
    // optional 0x / 0X prefix (python accepts it for base 16)
    if (end - begin >= 2 && text[begin] == '0' &&
        (text[begin + 1] == 'x' || text[begin + 1] == 'X')) {
        begin += 2;
    }
    if (begin == end) return false;

    long long acc = 0;
    bool any_digit = false;
    bool last_was_digit = false;
    for (std::size_t i = begin; i < end; ++i) {
        const char c = text[i];
        if (c == '_') {
            // python forbids leading/trailing/doubled underscores; keep it simple and
            // only accept an underscore that sits between two digits
            if (!last_was_digit) return false;
            last_was_digit = false;
            continue;
        }
        const int v = hex_value(c);
        if (v < 0) return false;
        acc = acc * 16 + v;
        any_digit = true;
        last_was_digit = true;
    }
    if (!any_digit || !last_was_digit) return false;

    out = static_cast<int>(negative ? -acc : acc);
    return true;
}

Bgr hex_to_bgr(std::string_view value, Bgr fallback) {
    // oracle: h = str(value).lstrip("#"); r,g,b = int(h[0:2],16), int(h[2:4],16), int(h[4:6],16)
    const std::string h = lstrip_hash(value);
    if (h.size() < 6) return fallback;

    int r = 0, g = 0, b = 0;
    if (!parse_hex_int(std::string_view(h).substr(0, 2), r)) return fallback;
    if (!parse_hex_int(std::string_view(h).substr(2, 2), g)) return fallback;
    if (!parse_hex_int(std::string_view(h).substr(4, 2), b)) return fallback;

    // python int() can go out of the 0..255 range for things like "#-1-1-1"-adjacent
    // slicing; clamp like QColor would rather than wrap
    auto clamp = [](int v) -> std::uint8_t {
        if (v < 0) return 0;
        if (v > 255) return 255;
        return static_cast<std::uint8_t>(v);
    };
    return Bgr{clamp(b), clamp(g), clamp(r)};
}

}  // namespace clarity::core
