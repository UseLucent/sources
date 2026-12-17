#pragma once

#include <cstdint>
#include <string_view>

namespace clarity::core {

struct Version {
    uint16_t major;
    uint16_t minor;
    uint16_t patch;
};

// Compiled-in version, taken from the CMake project version.
Version version();

// "3.0.0" - also the string reported to the server as client_ver.
std::string_view version_string();

// Build identity: filled in by the build script so a support log can name the exact
// build. Mirrors the Python build's stamp file behaviour.
std::string_view build_stamp();

}  // namespace clarity::core
