#include "core/version.h"

namespace clarity::core {
namespace {

// Parsed at compile time from the single source of truth (CMake project version).
constexpr Version kVersion = [] {
    Version v{0, 0, 0};
    std::string_view s = CLARITY_VERSION;
    auto take = [&s](uint16_t& out) {
        uint32_t acc = 0;
        bool any = false;
        while (!s.empty() && s.front() >= '0' && s.front() <= '9') {
            acc = acc * 10 + static_cast<uint32_t>(s.front() - '0');
            s.remove_prefix(1);
            any = true;
        }
        if (!s.empty() && s.front() == '.') s.remove_prefix(1);
        if (any) out = static_cast<uint16_t>(acc);
    };
    take(v.major);
    take(v.minor);
    take(v.patch);
    return v;
}();

#ifndef CLARITY_BUILD_STAMP
#define CLARITY_BUILD_STAMP "dev"
#endif

}  // namespace

Version version() { return kVersion; }
std::string_view version_string() { return CLARITY_VERSION; }
std::string_view build_stamp() { return CLARITY_BUILD_STAMP; }

}  // namespace clarity::core
