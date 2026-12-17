#include "core/hwid.h"

#include "core/crypto.h"

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <intrin.h>
#include <string>
#include <vector>

namespace clarity::core {
namespace {

// 'RSMB' - raw SMBIOS firmware table
constexpr DWORD kRawSmbios = 0x52534D42;

struct SmbiosView {
    std::vector<std::uint8_t> raw;
    bool ok = false;
};

SmbiosView read_smbios() {
    SmbiosView view;
    const DWORD size = ::GetSystemFirmwareTable(kRawSmbios, 0, nullptr, 0);
    if (size == 0 || size > 4u * 1024u * 1024u) return view;

    view.raw.resize(size);
    const DWORD written = ::GetSystemFirmwareTable(kRawSmbios, 0, view.raw.data(), size);
    if (written == 0 || written > size) {
        view.raw.clear();
        return view;
    }
    view.raw.resize(written);
    view.ok = true;
    return view;
}

// SMBIOS strings live after the formatted area: NUL-separated, double-NUL terminated,
// 1-based index. Returns empty for index 0 ("not specified") or a bad index.
std::string smbios_string(const std::vector<std::uint8_t>& raw, std::size_t struct_start,
                          std::uint8_t struct_len, std::uint8_t index) {
    if (index == 0) return {};

    std::size_t p = struct_start + struct_len;
    if (p >= raw.size()) return {};

    for (std::uint8_t i = 1; i < index; ++i) {
        while (p < raw.size() && raw[p] != 0) ++p;
        if (p >= raw.size()) return {};
        ++p;                                  // skip the NUL
        if (p < raw.size() && raw[p] == 0) return {};   // end of the string table
    }

    std::string out;
    while (p < raw.size() && raw[p] != 0) out.push_back(static_cast<char>(raw[p++]));
    return out;
}

std::string trim(std::string s) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    while (!s.empty() && !not_space(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && !not_space(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

}  // namespace

std::string baseboard_serial() {
    const auto view = read_smbios();
    if (!view.ok || view.raw.size() < 8) return {};

    // header: 4 bytes used-size, 2 major, 2 minor, then the structure table
    std::size_t p = 8;
    while (p + 4 <= view.raw.size()) {
        const std::uint8_t type = view.raw[p];
        const std::uint8_t len = view.raw[p + 1];
        if (len < 4) break;
        if (type == 127) break;               // end-of-table
        if (p + len > view.raw.size()) break;

        if (type == 2 && len > 0x07) {        // Baseboard, serial at 0x07
            const std::string serial =
                smbios_string(view.raw, p, len, view.raw[p + 0x07]);
            if (!serial.empty()) return trim(serial);
        }

        // advance past the formatted area and its string table
        std::size_t next = p + len;
        while (next + 1 < view.raw.size() &&
               !(view.raw[next] == 0 && view.raw[next + 1] == 0)) {
            ++next;
        }
        p = next + 2;
    }
    return {};
}

std::string processor_id() {
    int regs[4] = {0, 0, 0, 0};
    __cpuid(regs, 1);

    char buf[32];
    // Win32_Processor.ProcessorId renders EDX then EAX, 8 uppercase hex digits each
    std::snprintf(buf, sizeof(buf), "%08X%08X",
                  static_cast<unsigned>(regs[3]), static_cast<unsigned>(regs[0]));
    return buf;
}

std::string get_hwid() {
    const std::string serial = baseboard_serial();
    const std::string cpu = processor_id();
    if (serial.empty() && cpu.empty()) return UNKNOWN_HWID;

    const std::string raw = serial + "-" + cpu + HWID_SUFFIX;

    std::uint8_t digest[crypto::SHA256_LEN]{};
    crypto::sha256(crypto::byte_span(
                       reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()),
                   digest);

    std::string hex = crypto::to_hex(crypto::byte_span(digest, crypto::SHA256_LEN));
    for (char& c : hex) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return hex;
}

}  // namespace clarity::core
