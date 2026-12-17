#pragma once
// Port of get_hwid (oracle main.py:292-299).
//
// The oracle shells out to `wmic` twice and hashes the result. The C++ replaces wmic with
// native reads (SMBIOS + CPUID) because wmic is deprecated and flashes a console window
// from a GUI process - but it must produce the *same* raw string, otherwise a machine's
// fingerprint would change between builds and every existing device binding would break.
//
//   raw  = "<baseboard serial>-<processor id>-CLARITY-V3"
//   hwid = sha256(raw).hex().upper()

#include <string>

namespace clarity::core {

// SMBIOS type 2 "Serial Number". Empty when the firmware does not expose it.
std::string baseboard_serial();

// CPUID leaf 1 as Win32_Processor.ProcessorId renders it: 8 hex digits of EDX (feature
// bits) followed by 8 of EAX (family/model/stepping), uppercase.
std::string processor_id();

// oracle returns "UNKNOWN-HWID" when the reads fail
inline constexpr const char* UNKNOWN_HWID = "UNKNOWN-HWID";
inline constexpr const char* HWID_SUFFIX = "-CLARITY-V3";

std::string get_hwid();

}  // namespace clarity::core
