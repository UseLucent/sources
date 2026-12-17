// Parity test: machine fingerprint.
//
// Two levels, deliberately separate:
//   1. The HASH step is machine-independent: given the oracle's raw string, we must
//      produce the oracle's hash. This is the part that cannot be allowed to drift, because
//      it is what a device binding is keyed on.
//   2. The INPUT step (SMBIOS serial + CPUID) is machine-specific: the port replaced wmic
//      with native reads, so on the machine that generated the fixture the values must match.
//      A different machine legitimately produces different values - reported as a note.

#include "check.h"
#include "core/crypto.h"
#include "core/hwid.h"
#include "parity/fixture_io.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <string>

namespace {

using nlohmann::json;
using clarity::fixture::load_text;

std::string hash_like_oracle(const std::string& raw) {
    std::uint8_t digest[clarity::core::crypto::SHA256_LEN]{};
    clarity::core::crypto::sha256(
        clarity::core::crypto::byte_span(
            reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()),
        digest);
    std::string hex = clarity::core::crypto::to_hex(
        clarity::core::crypto::byte_span(digest, clarity::core::crypto::SHA256_LEN));
    for (char& c : hex) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return hex;
}

}  // namespace

int run();

int main() {
    clarity::check::setup();
    return clarity::check::guard(run);
}

int run() {
    using namespace clarity::core;

    const auto f = json::parse(load_text("hwid"));

    const std::string raw = f.at("raw").get<std::string>();
    const std::string want_hash = f.at("hash").get<std::string>();
    const std::string serial = f.at("baseboard_serial").get<std::string>();
    const std::string cpu = f.at("processor_id").get<std::string>();
    const std::string suffix = f.at("suffix").get<std::string>();

    // --- 1. the string layout is what the oracle builds ----------------------
    CHECK_EQ(suffix, std::string(HWID_SUFFIX));
    CHECK_EQ(raw, serial + "-" + cpu + suffix);

    // --- 2. the hash step is exact ------------------------------------------
    CHECK_EQ(hash_like_oracle(raw), want_hash);
    CHECK_EQ(want_hash.size(), 64u);
    CHECK(std::all_of(want_hash.begin(), want_hash.end(),
                      [](unsigned char c) { return std::isupper(c) || std::isdigit(c); }));

    // --- 3. live reads produce the oracle's inputs on this machine -----------
    const std::string live_serial = baseboard_serial();
    const std::string live_cpu = processor_id();
    std::printf("  serial: oracle \"%s\" live \"%s\"\n", serial.c_str(), live_serial.c_str());
    std::printf("  cpu   : oracle \"%s\" live \"%s\"\n", cpu.c_str(), live_cpu.c_str());

    CHECK_MSG(live_cpu == cpu,
              "CPUID mismatch: live " + live_cpu + " vs oracle " + cpu);
    CHECK_MSG(live_serial == serial,
              "SMBIOS baseboard serial mismatch: live \"" + live_serial +
                  "\" vs oracle \"" + serial + "\" - the fingerprint would differ "
                  "from the python build on this machine");

    // --- 4. end to end ------------------------------------------------------
    const std::string live = get_hwid();
    std::printf("  hwid  : %s\n", live.c_str());
    CHECK_EQ(live, want_hash);
    CHECK_EQ(get_hwid().size(), 64u);
    CHECK(live != std::string(UNKNOWN_HWID));

    return clarity::check::finish("hwid_parity");
}
