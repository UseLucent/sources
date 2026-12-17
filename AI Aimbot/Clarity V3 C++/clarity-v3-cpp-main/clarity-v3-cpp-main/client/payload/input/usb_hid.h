#pragma once
// Port of the ClarityAim virtual-USB backend (oracle main.py:537-1115).
//
// The heaviest backend: it loads hc.dll (a Go/CGO virtual USB HID server), creates a server
// + bus + virtual mouse, and runs two threads - a raw-input relay that captures the player's
// real mouse, and a 1 kHz pump that merges those deltas with ours and emits through the single
// virtual device. Passthrough is always on: without it the game binds to the virtual mouse and
// ignores the physical one.
//
// Layout notes that matter (oracle :546-556): the Go struct is naturally aligned, so DX sits
// at offset 2 after one pad byte - NOT packed. The static_asserts below pin that.

#include "payload/input/backend.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace clarity::payload::input {

// oracle _CAServerConfig (:537-544)
struct alignas(8) CaServerConfig {
    const char* addr;
    std::uint64_t connection_timeout_ms;
    std::uint64_t device_handler_connect_timeout_ms;
    std::uint32_t write_batch_flush_interval_ms;
};

// oracle _CAMouseState (:546-556)
struct CaMouseState {
    std::uint8_t buttons;
    std::int16_t dx;
    std::int16_t dy;
    std::int16_t wheel;
    std::int16_t pan;
};

static_assert(offsetof(CaMouseState, dx) == 2, "DX must land at offset 2 (natural alignment)");
static_assert(sizeof(CaMouseState) == 10, "CaMouseState size must match the CGO struct");
static_assert(offsetof(CaServerConfig, connection_timeout_ms) == 8, "config layout");

// oracle _CA_BTN (:558). The oracle falls back to 0x01 for an unknown name.
std::uint8_t ca_button_bit(std::string_view button);

// The seven exports, behind a seam so tests can fake the DLL.
class HcApi {
public:
    virtual ~HcApi() = default;
    virtual std::uint8_t NewUSBServer(CaServerConfig* cfg, std::uint64_t* out_server,
                                      void* ctx) = 0;
    virtual std::uint8_t CloseUSBServer(std::uint64_t server) = 0;
    virtual std::uint8_t CreateUSBBus(std::uint64_t server, std::uint32_t* out_bus) = 0;
    virtual std::uint8_t RemoveUSBBus(std::uint64_t server, std::uint32_t bus) = 0;
    virtual std::uint8_t CreateMouseDevice(std::uint64_t server, std::uint64_t* out_dev,
                                           std::uint32_t bus, std::uint8_t port,
                                           std::uint16_t vid, std::uint16_t pid) = 0;
    virtual std::uint8_t SetMouseDeviceState(std::uint64_t dev, const CaMouseState& state) = 0;
    virtual std::uint8_t RemoveMouseDevice(std::uint64_t dev) = 0;
};

// oracle _ca_find_dll (:561-580): exe dir / module dir / cwd, each also with "extra\\".
std::optional<std::string> find_hc_dll(std::string_view name);

// Loads hc.dll and resolves every export (oracle :869-909). Throws with the oracle's
// messages on a missing file, a bad load, or a missing export.
std::unique_ptr<HcApi> load_hc_api(const std::string& path);

// oracle _ca_stable_vidpid (:583-598). Deterministic per machine: python's Mersenne
// Twister seeding and draws are reproduced exactly so the fixture matches.
std::pair<std::uint16_t, std::uint16_t> stable_vidpid(std::uint64_t node);

// Best-effort GetAdaptersInfo MAC, standing in for uuid.getnode().
std::uint64_t machine_node();

// First six raw MT19937 outputs for a seed; exposed so the python-compatible seeding
// can be pinned instead of trusted.
std::array<std::uint32_t, 6> py_random_probe(std::uint64_t seed);

class UsbHidBackend final : public InputBackend {
public:
    using ApiLoader = std::function<std::unique_ptr<HcApi>(const std::string&)>;
    using LogFn = std::function<void(const std::string&)>;
    using SleepFn = std::function<void(double)>;

    struct Options {
        ApiLoader load_api;                 // empty -> load_hc_api
        LogFn log;                          // empty -> stdout
        SleepFn sleep;                      // empty -> real Sleep
        std::optional<std::uint64_t> node;  // empty -> machine_node()
        std::optional<std::string> dll_path;  // empty -> find_hc_dll()
        bool passthrough = true;            // oracle hardcodes true (:833)
        bool start_threads = true;          // port-only seam: tests run without relay/pump
    };

    UsbHidBackend();
    explicit UsbHidBackend(Options options);
    ~UsbHidBackend() override;

    void move(int dx, int dy) override;
    void click(std::string_view button) override;
    void reset() override;
    bool is_available() override;

    // observability for tests / status lines
    std::uint64_t emit_ok() const { return emit_ok_; }
    std::uint64_t emit_fail() const { return emit_fail_; }
    std::uint16_t vid() const { return vid_; }
    std::uint16_t pid() const { return pid_; }

private:
    void init_dll(std::string_view name);   // oracle _init_dll
    void init_device();                     // oracle _init_device
    void start_passthrough();               // oracle _start_passthrough
    bool emit(int dx, int dy, int buttons, int wheel = 0);  // oracle _emit
    void status();                          // oracle _status
    void teardown();                        // oracle _teardown
    void click_direct(std::uint8_t bit);    // oracle _click_direct
    void pump_loop();                       // oracle _pump_loop

    // relay
    static LRESULT CALLBACK relay_proc(HWND, UINT, WPARAM, LPARAM);
    void relay_loop();
    void handle_raw(std::uintptr_t lparam);
    bool is_our_device(void* device);

    Options opts_;
    std::unique_ptr<HcApi> dll_;
    std::string dll_path_;

    std::uint64_t server_ = 0;
    std::uint32_t bus_ = 0;
    std::uint64_t dev_ = 0;

    std::uint8_t buttons_ = 0;
    std::map<std::uint8_t, double> btn_release_;
    double accx_ = 0.0;
    double accy_ = 0.0;
    bool closed_ = false;
    bool pump_run_ = false;

    std::uint16_t vid_ = 0;
    std::uint16_t pid_ = 0;

    std::uint64_t emit_ok_ = 0;
    std::uint64_t emit_fail_ = 0;
    std::uint64_t emit_exc_ = 0;
    bool first_ok_logged_ = false;
    double status_ts_ = 0.0;
    std::uint64_t status_ok_mark_ = 0;

    struct Relay;      // raw-input thread, pimpl (windows.h stays out of this header)
    struct Internals;
    std::unique_ptr<Relay> relay_;
    std::unique_ptr<Internals> internals_;
};

}  // namespace clarity::payload::input
