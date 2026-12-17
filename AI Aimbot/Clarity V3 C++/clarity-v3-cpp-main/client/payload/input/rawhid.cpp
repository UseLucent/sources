#include "payload/input/rawhid.h"

#include "payload/input/usb_hid.h"   // ca_button_bit

#include <windows.h>
#include <hidclass.h>
#include <hidsdi.h>
#include <setupapi.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace clarity::payload::input {
namespace {

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

double steady_now() {
    return static_cast<double>(GetTickCount64()) / 1000.0;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                      nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

class Win32HidDevice final : public HidDevice {
public:
    explicit Win32HidDevice(HANDLE handle) : handle_(handle) {}
    ~Win32HidDevice() override { close(); }

    // hidapi's write() sends an output report whose first byte is the report id, so the
    // caller hands us the whole 65-byte buffer including that prefix.
    bool write(std::span<const std::uint8_t> bytes) override {
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const BOOL ok = WriteFile(handle_, bytes.data(), static_cast<DWORD>(bytes.size()),
                                  &written, nullptr);
        return ok && written == bytes.size();
    }

    void close() override {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }

    bool is_open() const override { return handle_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

bool matches_known(std::uint16_t vid, std::uint16_t pid) {
    for (const auto& known : kRawHidKnownIds) {
        if (vid == known.vid && pid == known.pid) return true;
    }
    return false;
}

// usage page/usage of an opened interface, from its preparsed caps
bool matches_vendor_usage(HANDLE device) {
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    if (!HidD_GetPreparsedData(device, &preparsed)) return false;

    HIDP_CAPS caps{};
    const NTSTATUS status = HidP_GetCaps(preparsed, &caps);
    HidD_FreePreparsedData(preparsed);

    return status >= 0 && caps.UsagePage == kRawHidUsagePage &&
           caps.Usage == kRawHidUsage;
}

}  // namespace

std::array<std::uint8_t, kRawHidReportLen + 1> make_move_report(int dx, int dy, int wheel,
                                                               std::uint8_t buttons) {
    std::array<std::uint8_t, kRawHidReportLen + 1> report{};
    report[0] = kRawHidReportId;
    report[1] = kRawHidCmdMove;
    report[2] = static_cast<std::uint8_t>(std::clamp(dx, -127, 127) & 0xFF);
    report[3] = static_cast<std::uint8_t>(std::clamp(dy, -127, 127) & 0xFF);
    report[4] = static_cast<std::uint8_t>(std::clamp(wheel, -127, 127) & 0xFF);
    report[5] = static_cast<std::uint8_t>(buttons & 0xFF);
    return report;
}

std::unique_ptr<HidDevice> open_raw_hid() {
    GUID guid{};
    HidD_GetHidGuid(&guid);

    HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return nullptr;

    struct Candidate {
        std::wstring path;
        bool known = false;
    };
    std::vector<Candidate> candidates;

    for (DWORD index = 0;; ++index) {
        SP_DEVICE_INTERFACE_DATA iface{};
        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(set, nullptr, &guid, index, &iface)) break;

        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &needed, nullptr);
        if (needed == 0) continue;

        std::vector<std::uint8_t> buffer(needed);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, needed, nullptr, nullptr)) {
            continue;
        }

        // probe the interface to read its caps, then keep the path only
        HANDLE probe = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   0, nullptr);
        if (probe == INVALID_HANDLE_VALUE) continue;

        const bool vendor_usage = matches_vendor_usage(probe);
        HIDD_ATTRIBUTES attrs{};
        attrs.Size = sizeof(attrs);
        const bool have_attrs = HidD_GetAttributes(probe, &attrs) != FALSE;
        CloseHandle(probe);

        if (!vendor_usage) continue;
        candidates.push_back(
            {detail->DevicePath, have_attrs && matches_known(attrs.VendorID, attrs.ProductID)});
    }
    SetupDiDestroyDeviceInfoList(set);

    if (candidates.empty()) return nullptr;
    // a known id wins, otherwise first found
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.known && !b.known; });

    HANDLE device = CreateFileW(candidates.front().path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                nullptr);
    if (device == INVALID_HANDLE_VALUE) return nullptr;
    return std::make_unique<Win32HidDevice>(device);
}

RawHidBackend::RawHidBackend() : RawHidBackend(Options{}) {}

RawHidBackend::RawHidBackend(Options options) : opts_(std::move(options)) {
    if (!opts_.find) opts_.find = &open_raw_hid;
    if (!opts_.log) opts_.log = &default_log;
    if (!opts_.now) opts_.now = &steady_now;
}

RawHidBackend::~RawHidBackend() { reset(); }

// Reopen at most once a second while nothing is attached, so a missing board costs one
// enumeration per second rather than one per frame.
bool RawHidBackend::ensure_open() {
    if (device_ && device_->is_open()) return true;

    const double now = opts_.now();
    if (now < next_retry_) return false;
    next_retry_ = now + 1.0;

    device_ = opts_.find();
    if (!device_ || !device_->is_open()) {
        device_.reset();
        return false;
    }
    opts_.log("[RP2040] raw-HID inject interface opened");
    return true;
}

bool RawHidBackend::send(int dx, int dy, int wheel, std::uint8_t buttons) {
    if (!ensure_open()) return false;

    const auto report = make_move_report(dx, dy, wheel, buttons);
    try {
        if (device_->write(std::span<const std::uint8_t>(report))) {
            ++sends_;
            return true;
        }
    } catch (const std::exception& e) {
        opts_.log("[RP2040] write error: " + std::string(e.what()));
    }

    ++failures_;
    // drop it and throttle the reopen, exactly like the reference sender
    try {
        device_->close();
    } catch (...) {
    }
    device_.reset();
    next_retry_ = opts_.now() + 1.0;
    return false;
}

void RawHidBackend::move(int dx, int dy) {
    // no zero guard: the firmware treats every report as a state update
    (void)send(dx, dy, 0, 0);
}

void RawHidBackend::click(std::string_view button) {
    const std::uint8_t bit = ca_button_bit(button);
    (void)send(0, 0, 0, bit);    // down
    (void)send(0, 0, 0, 0x00);   // up
}

void RawHidBackend::reset() {
    if (device_) {
        try {
            device_->close();
        } catch (...) {
        }
        device_.reset();
    }
}

bool RawHidBackend::is_available() { return device_ != nullptr && device_->is_open(); }

}  // namespace clarity::payload::input
