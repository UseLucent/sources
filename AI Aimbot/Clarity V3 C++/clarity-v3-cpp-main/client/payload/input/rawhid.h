#pragma once
// Raw-HID mouse injection for RP2040 / RP2350 (ported from Clarity Makcu V2.2).
//
// The firmware exposes a vendor HID interface instead of a CDC COM port, which removes the
// whole COM-port failure class: no enumeration, no stale port list, no CDC stalls. Both
// chips share the wire format.
//
// Protocol, confirmed against the UF2 report descriptor and the reference sender:
//   write report ID 0x02 followed by a 64-byte report; a move is
//   [0x01][dx][dy][wheel][buttons] with dx/dy/wheel clamped to +-127.
//   A click is the same packet sent with only the button bit set, then cleared.
//
// Discovery is by the vendor usage (page 0xFF00, usage 0x01), never by VID/PID: known ids
// are only a preference when several vendor-HID devices exist. Everything here is
// fail-soft - a USB hiccup must not take the aim loop down - and reopening is throttled.

#include "payload/input/backend.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace clarity::payload::input {

// Known-good identifiers from the shipped firmware, used only to rank candidates.
struct HidVidPid {
    std::uint16_t vid;
    std::uint16_t pid;
};

inline constexpr HidVidPid kRawHidKnownIds[] = {{0x239A, 0xCAFE}, {0x045E, 0x00CB}};
inline constexpr std::uint16_t kRawHidUsagePage = 0xFF00;
inline constexpr std::uint16_t kRawHidUsage = 0x01;
inline constexpr std::uint8_t kRawHidReportId = 0x02;
inline constexpr std::size_t kRawHidReportLen = 64;
inline constexpr std::uint8_t kRawHidCmdMove = 0x01;

class HidDevice {
public:
    virtual ~HidDevice() = default;
    virtual bool write(std::span<const std::uint8_t> bytes) = 0;
    virtual void close() = 0;
    virtual bool is_open() const = 0;
};

// Opens the first vendor-HID interface matching the usage, preferring a known id.
// Returns null when nothing matches.
std::unique_ptr<HidDevice> open_raw_hid();

class RawHidBackend final : public InputBackend {
public:
    using Finder = std::function<std::unique_ptr<HidDevice>()>;
    using LogFn = std::function<void(const std::string&)>;
    using ClockFn = std::function<double()>;

    struct Options {
        Finder find;        // empty -> open_raw_hid
        LogFn log;          // empty -> stdout
        ClockFn now;        // empty -> steady seconds; injectable for the retry test
    };

    RawHidBackend();
    explicit RawHidBackend(Options options);
    ~RawHidBackend() override;

    void move(int dx, int dy) override;
    void click(std::string_view button) override;
    void reset() override;
    bool is_available() override;

    // test/status observability
    std::uint64_t sends() const { return sends_; }
    std::uint64_t failures() const { return failures_; }

private:
    bool send(int dx, int dy, int wheel, std::uint8_t buttons);
    bool ensure_open();

    Options opts_;
    std::unique_ptr<HidDevice> device_;
    double next_retry_ = 0.0;
    std::uint64_t sends_ = 0;
    std::uint64_t failures_ = 0;
};

// Builds the report for a move. Exposed so the exact bytes can be asserted.
std::array<std::uint8_t, kRawHidReportLen + 1> make_move_report(int dx, int dy, int wheel,
                                                               std::uint8_t buttons);

}  // namespace clarity::payload::input
