#include "payload/input/usb_hid.h"

#include "core/config.h"

#include <windows.h>
#include <iphlpapi.h>
#include <timeapi.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>


namespace clarity::payload::input {
namespace {

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

void default_sleep(double seconds) {
    const double ms = std::ceil(seconds * 1000.0);
    Sleep(static_cast<DWORD>(ms < 0 ? 0 : ms));
}

std::string widen_ansi(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                      nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n,
                        nullptr, nullptr);
    return out;
}

// ---------------------------------------------------------------------------
// python random.Random compatibility (seed -> init_by_array; MT19937)
// ---------------------------------------------------------------------------
class PyRandom {
public:
    explicit PyRandom(std::uint64_t seed) {
        // CPython seeds from the absolute value as little-endian 32-bit words, using
        // ceil(nbits / 32) words. Exact multiples of 32 must NOT gain a spare zero word:
        // that changes how often the key index wraps inside init_by_array, and with it
        // every draw.
        unsigned nbits = 0;
        for (std::uint64_t v = seed; v; v >>= 1) ++nbits;
        const std::size_t keyused = nbits == 0 ? 1 : (nbits - 1) / 32 + 1;
        std::vector<std::uint32_t> key(keyused, 0);
        for (std::size_t i = 0; i < keyused; ++i) {
            key[i] = static_cast<std::uint32_t>((seed >> (32 * i)) & 0xFFFFFFFFu);
        }
        init_by_array(key.data(), keyused);
    }

    std::uint32_t genrand() {
        if (index_ >= kLen) {
            twist();
        }
        std::uint32_t y = mt_[index_++];
        y ^= y >> 11;
        y ^= (y << 7) & 0x9D2C5680u;
        y ^= (y << 15) & 0xEFC60000u;
        y ^= y >> 18;
        return y;
    }

    // random.getrandbits(k) for k <= 32
    std::uint32_t getrandbits(unsigned k) { return genrand() >> (32 - k); }

    // random._randbelow_with_getrandbits
    std::uint32_t randbelow(std::uint32_t n) {
        if (n == 0) return 0;
        const unsigned k = bit_length(n);
        std::uint32_t r = getrandbits(k);
        while (r >= n) r = getrandbits(k);
        return r;
    }

    template <typename T, std::size_t N>
    const T& choice(const std::array<T, N>& items) {
        return items[randbelow(static_cast<std::uint32_t>(N))];
    }

    std::uint32_t randint(std::uint32_t a, std::uint32_t b) {
        return a + randbelow(b + 1u - a);   // randrange(a, b+1)
    }

private:
    static constexpr std::size_t kLen = 624;
    static constexpr std::size_t kOffset = 397;

    static unsigned bit_length(std::uint32_t n) {
        unsigned bits = 0;
        while (n) {
            ++bits;
            n >>= 1;
        }
        return bits;
    }

    void init_genrand(std::uint32_t s) {
        mt_[0] = s;
        for (std::size_t i = 1; i < kLen; ++i) {
            mt_[i] = (1812433253u * (mt_[i - 1] ^ (mt_[i - 1] >> 30)) + static_cast<std::uint32_t>(i));
        }
        index_ = kLen;
    }

    void init_by_array(const std::uint32_t* key, std::size_t key_len) {
        init_genrand(19650218u);
        std::size_t i = 1;
        std::size_t j = 0;
        std::size_t k = kLen > key_len ? kLen : key_len;
        for (; k; --k) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1664525u)) + key[j] +
                     static_cast<std::uint32_t>(j);
            ++i;
            ++j;
            if (i >= kLen) {
                mt_[0] = mt_[kLen - 1];
                i = 1;
            }
            if (j >= key_len) j = 0;
        }
        for (k = kLen - 1; k; --k) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1566083941u)) -
                     static_cast<std::uint32_t>(i);
            ++i;
            if (i >= kLen) {
                mt_[0] = mt_[kLen - 1];
                i = 1;
            }
        }
        mt_[0] = 0x80000000u;
    }

    void twist() {
        for (std::size_t i = 0; i < kLen; ++i) {
            const std::uint32_t y = (mt_[i] & 0x80000000u) |
                                    (mt_[(i + 1) % kLen] & 0x7FFFFFFFu);
            mt_[i] = mt_[(i + kOffset) % kLen] ^ (y >> 1) ^ ((y & 1u) ? 0x9908B0DFu : 0u);
        }
        index_ = 0;
    }

    std::uint32_t mt_[kLen]{};
    std::size_t index_ = kLen;
};

}  // namespace

std::uint8_t ca_button_bit(std::string_view button) {
    if (button == "left") return 0x01;
    if (button == "right") return 0x02;
    if (button == "middle") return 0x04;
    if (button == "back") return 0x08;
    if (button == "forward") return 0x10;
    return 0x01;   // oracle .get(button, 0x01)
}

std::array<std::uint32_t, 6> py_random_probe(std::uint64_t seed) {
    PyRandom r(seed);
    std::array<std::uint32_t, 6> out{};
    for (auto& v : out) v = r.genrand();
    return out;
}

std::uint64_t machine_node() {
    ULONG size = 0;
    if (GetAdaptersInfo(nullptr, &size) != ERROR_BUFFER_OVERFLOW || size == 0) return 0;
    std::vector<std::uint8_t> buffer(size);
    auto* info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
    if (GetAdaptersInfo(info, &size) != ERROR_SUCCESS) return 0;

    for (auto* a = info; a != nullptr; a = a->Next) {
        if (a->AddressLength == 6) {
            std::uint64_t node = 0;
            for (int i = 0; i < 6; ++i) node = (node << 8) | a->Address[i];
            if (node != 0) return node;
        }
    }
    return 0;
}

std::pair<std::uint16_t, std::uint16_t> stable_vidpid(std::uint64_t node) {
    // oracle :589-598
    PyRandom rnd((node ^ 0xA5A5A5A5u) & 0xFFFFFFFFFFFFull);
    static constexpr std::array<std::uint16_t, 13> kVids = {
        0x046D, 0x1532, 0x1B1C, 0x045E, 0x093A, 0x30FA, 0x248A,
        0x04F2, 0x0C45, 0x1BCF, 0x25A7, 0x3938, 0x0461,
    };
    const std::uint16_t vid = rnd.choice(kVids);
    const std::uint16_t pid = static_cast<std::uint16_t>(rnd.randint(0x0002, 0xFFFD));
    return {vid, pid};
}

// ---------------------------------------------------------------------------
// DLL loading
// ---------------------------------------------------------------------------

namespace {

class Win32HcApi final : public HcApi {
public:
    explicit Win32HcApi(const std::string& path) {
        const std::wstring wide = [&] {
            const int n = MultiByteToWideChar(CP_UTF8, 0, path.data(),
                                              static_cast<int>(path.size()), nullptr, 0);
            std::wstring w(static_cast<std::size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()),
                                w.data(), n);
            return w;
        }();

        // oracle adds the DLL's own directory to the search path first (:861-865)
        const auto slash = path.find_last_of("\\/");
        if (slash != std::string::npos) {
            const std::string dir = path.substr(0, slash);
            const int n = MultiByteToWideChar(CP_UTF8, 0, dir.data(),
                                              static_cast<int>(dir.size()), nullptr, 0);
            std::wstring wdir(static_cast<std::size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, dir.data(), static_cast<int>(dir.size()),
                                wdir.data(), n);
            AddDllDirectory(wdir.c_str());
        }

        module_ = LoadLibraryW(wide.c_str());
        if (module_ == nullptr) {
            throw std::runtime_error("could not load hc.dll (err " +
                                     std::to_string(GetLastError()) +
                                     "); the 64-bit build is required");
        }

        new_server_ = resolve<NewServerFn>("NewUSBServer");
        close_server_ = resolve<CloseServerFn>("CloseUSBServer");
        create_bus_ = resolve<CreateBusFn>("CreateUSBBus");
        remove_bus_ = resolve<RemoveBusFn>("RemoveUSBBus");
        create_dev_ = resolve<CreateDeviceFn>("CreateMouseDevice");
        set_state_ = resolve<SetStateFn>("SetMouseDeviceState");
        remove_dev_ = resolve<RemoveDeviceFn>("RemoveMouseDevice");
    }

    ~Win32HcApi() override {
        if (module_) FreeLibrary(module_);
    }

    std::uint8_t NewUSBServer(CaServerConfig* cfg, std::uint64_t* out, void* ctx) override {
        return new_server_(cfg, out, ctx);
    }
    std::uint8_t CloseUSBServer(std::uint64_t server) override { return close_server_(server); }
    std::uint8_t CreateUSBBus(std::uint64_t server, std::uint32_t* out) override {
        return create_bus_(server, out);
    }
    std::uint8_t RemoveUSBBus(std::uint64_t server, std::uint32_t bus) override {
        return remove_bus_(server, bus);
    }
    std::uint8_t CreateMouseDevice(std::uint64_t server, std::uint64_t* out,
                                   std::uint32_t bus, std::uint8_t port, std::uint16_t vid,
                                   std::uint16_t pid) override {
        return create_dev_(server, out, bus, port, vid, pid);
    }
    std::uint8_t SetMouseDeviceState(std::uint64_t dev, const CaMouseState& state) override {
        return set_state_(dev, state);
    }
    std::uint8_t RemoveMouseDevice(std::uint64_t dev) override { return remove_dev_(dev); }

private:
    using NewServerFn = std::uint8_t (*)(CaServerConfig*, std::uint64_t*, void*);
    using CloseServerFn = std::uint8_t (*)(std::uint64_t);
    using CreateBusFn = std::uint8_t (*)(std::uint64_t, std::uint32_t*);
    using RemoveBusFn = std::uint8_t (*)(std::uint64_t, std::uint32_t);
    using CreateDeviceFn = std::uint8_t (*)(std::uint64_t, std::uint64_t*, std::uint32_t,
                                            std::uint8_t, std::uint16_t, std::uint16_t);
    using SetStateFn = std::uint8_t (*)(std::uint64_t, CaMouseState);
    using RemoveDeviceFn = std::uint8_t (*)(std::uint64_t);

    template <typename Fn>
    Fn resolve(const char* name) {
        auto* p = GetProcAddress(module_, name);
        if (p == nullptr) {
            throw std::runtime_error(std::string("hc.dll is missing export '") + name +
                                     "' (wrong or outdated hc.dll)");
        }
        return reinterpret_cast<Fn>(p);
    }

    HMODULE module_ = nullptr;
    NewServerFn new_server_ = nullptr;
    CloseServerFn close_server_ = nullptr;
    CreateBusFn create_bus_ = nullptr;
    RemoveBusFn remove_bus_ = nullptr;
    CreateDeviceFn create_dev_ = nullptr;
    SetStateFn set_state_ = nullptr;
    RemoveDeviceFn remove_dev_ = nullptr;
};

// raw-input relay (oracle ClarityAimRelay :660-813)
constexpr DWORD kRimTypeMouse = 0;
constexpr DWORD kRidInput = 0x10000003;
constexpr DWORD kRidiDeviceName = 0x20000007;
constexpr DWORD kRidevInputSink = 0x00000100;
constexpr DWORD kRidevRemove = 0x00000001;
constexpr UINT kMsgInput = 0x00FF;
constexpr UINT kMsgQuit = 0x0012;
constexpr std::intptr_t kHwndMessage = -3;
constexpr USHORT kMouseMoveAbsolute = 0x01;

struct RawInputDevice {
    USHORT usage_page;
    USHORT usage;
    DWORD flags;
    HWND target;
};

bool is_our_device_path(const std::string& path, std::uint16_t vid, std::uint16_t pid) {
    char want[32];
    std::snprintf(want, sizeof(want), "VID_%04X&PID_%04X", vid, pid);
    return path.find(want) != std::string::npos;
}

std::string device_name(HANDLE device) {
    UINT size = 0;
    if (GetRawInputDeviceInfoW(device, kRidiDeviceName, nullptr, &size) != 0 || size == 0) {
        return {};
    }
    std::wstring buf(size + 1, L'\0');
    if (GetRawInputDeviceInfoW(device, kRidiDeviceName, buf.data(), &size) < 0) return {};
    buf.resize(size);
    return widen_ansi(buf);
}

}  // namespace

std::unique_ptr<HcApi> load_hc_api(const std::string& path) {
    return std::make_unique<Win32HcApi>(path);
}

std::optional<std::string> find_hc_dll(std::string_view name) {
    std::vector<std::string> bases;
    std::array<wchar_t, MAX_PATH> exe{};
    if (GetModuleFileNameW(nullptr, exe.data(), MAX_PATH) > 0) {
        std::wstring w(exe.data());
        const auto slash = w.find_last_of(L"\\/");
        if (slash != std::wstring::npos) bases.push_back(widen_ansi(w.substr(0, slash)));
    }
    bases.push_back(".");
    for (const auto& base : bases) {
        for (const std::string& sub : {base, base + "\\extra"}) {
            for (const std::string& fn : {std::string(name), std::string("hc.dll")}) {
                const std::string candidate = sub + "\\" + fn;
                const DWORD attr = GetFileAttributesA(candidate.c_str());
                if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    return candidate;
                }
            }
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------

struct UsbHidBackend::Internals {
    std::mutex lock;
    HANDLE thread = nullptr;
    DWORD thread_id = 0;
    HWND hwnd = nullptr;
    HANDLE ready = nullptr;

    // relay state
    std::atomic<int> dx{0};
    std::atomic<int> dy{0};
    std::atomic<int> wheel{0};
    std::atomic<int> buttons{0};
    std::atomic<bool> running{true};
    std::map<HANDLE, bool> ignore;
};

struct UsbHidBackend::Relay {};

UsbHidBackend::UsbHidBackend() : UsbHidBackend(Options{}) {}

UsbHidBackend::UsbHidBackend(Options options) : opts_(std::move(options)) {
    if (!opts_.load_api) opts_.load_api = &load_hc_api;
    if (!opts_.log) opts_.log = &default_log;
    if (!opts_.sleep) opts_.sleep = &default_sleep;
    internals_ = std::make_unique<Internals>();

    const std::uint64_t node = opts_.node ? *opts_.node : machine_node();
    std::tie(vid_, pid_) = stable_vidpid(node);

    opts_.log("[ClarityAim] init start (passthrough=ON)");
    try {
        init_dll("hc.dll");
        init_device();
        if (opts_.passthrough && opts_.start_threads) start_passthrough();
        opts_.log("[ClarityAim] READY - dll=" + dll_path_ + " vid=" + [&] {
            char b[16];
            std::snprintf(b, sizeof(b), "%04X", vid_);
            return std::string(b);
        }() + " pid=" + [&] {
            char b[16];
            std::snprintf(b, sizeof(b), "%04X", pid_);
            return std::string(b);
        }());
        opts_.log("[ClarityAim] mode: PASSTHROUGH - your real mouse is captured and merged "
                  "with AI aim through the one virtual mouse; hide your real mouse from the "
                  "game with HidHide.");
    } catch (const std::exception& e) {
        opts_.log("[ClarityAim] INIT FAILED - " + std::string(e.what()));
        opts_.log("[ClarityAim] backend is inactive; pick 'sendinput' if you don't need "
                  "ClarityAim, or fix the above and restart the loop.");
        teardown();
    }
}

UsbHidBackend::~UsbHidBackend() { teardown(); }

void UsbHidBackend::init_dll(std::string_view name) {
    if (opts_.dll_path) {
        dll_path_ = *opts_.dll_path;
    } else {
        const auto found = find_hc_dll(name);
        if (!found) {
            throw std::runtime_error(
                "hc.dll not found next to Clarity.exe. Run "
                "ClarityAim_installer.bat to set up the ClarityAim method.");
        }
        dll_path_ = *found;
    }
    opts_.log("[ClarityAim] loading DLL: " + dll_path_);
    try {
        dll_ = opts_.load_api(dll_path_);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("could not load hc.dll (") + e.what() + ")");
    }
    opts_.log("[ClarityAim] DLL loaded, all exports resolved");
}

void UsbHidBackend::init_device() {
    CaServerConfig cfg{nullptr, 30000, 5000, 1};
    std::uint64_t server = 0;
    std::string used = "3241";
    std::uint8_t ok = dll_->NewUSBServer(&cfg, &server, nullptr);
    if (!ok) {
        opts_.log("[ClarityAim] port 3241 busy - retrying on 3243...");
        cfg.addr = "0.0.0.0:3243";
        ok = dll_->NewUSBServer(&cfg, &server, nullptr);
        used = "3243";
    }
    if (!ok) {
        throw std::runtime_error("NewUSBServer failed on 3241 and 3243; a previous server "
                                 "is still running (a reboot clears it)");
    }
    server_ = server;
    opts_.log("[ClarityAim] USB server up on port " + used);

    std::uint32_t bus = 0;
    if (!dll_->CreateUSBBus(server_, &bus)) {
        throw std::runtime_error("CreateUSBBus failed; the virtual USB host controller "
                                 "isn't responding (driver installed and rebooted?)");
    }
    bus_ = bus;
    opts_.log("[ClarityAim] USB bus created (id=" + std::to_string(bus_) + ")");

    std::uint64_t dev = 0;
    if (!dll_->CreateMouseDevice(server_, &dev, bus_, 1, vid_, pid_)) {
        throw std::runtime_error("CreateMouseDevice failed; the ClarityAim driver isn't "
                                 "installed. Run ClarityAim_installer.bat, then REBOOT.");
    }
    dev_ = dev;
    opts_.log("[ClarityAim] virtual mouse created - waiting 1.5s for Windows to enumerate it...");
    opts_.sleep(1.5);
    opts_.log("[ClarityAim] virtual mouse enumerated");
}

bool UsbHidBackend::emit(int dx, int dy, int buttons, int wheel) {
    if (dev_ == 0) return false;
    CaMouseState st{
        static_cast<std::uint8_t>(buttons & 0xFF),
        static_cast<std::int16_t>(std::clamp(dx, -32767, 32767)),
        static_cast<std::int16_t>(std::clamp(dy, -32767, 32767)),
        static_cast<std::int16_t>(std::clamp(wheel, -32767, 32767)),
        0,
    };
    std::uint8_t ret = 0;
    try {
        ret = dll_->SetMouseDeviceState(dev_, st);
    } catch (const std::exception& e) {
        ++emit_exc_;
        if (emit_exc_ <= 3 || emit_exc_ % 1000 == 0) {
            opts_.log("[ClarityAim] emit EXCEPTION (#" + std::to_string(emit_exc_) + "): " +
                      e.what());
        }
        return false;
    }
    if (ret) {
        ++emit_ok_;
        if (!first_ok_logged_) {
            first_ok_logged_ = true;
            opts_.log("[ClarityAim] first movement injected OK - device is live");
        }
        return true;
    }
    ++emit_fail_;
    if (emit_fail_ <= 3 || emit_fail_ % 1000 == 0) {
        opts_.log("[ClarityAim] SetMouseDeviceState returned FAIL (#" +
                  std::to_string(emit_fail_) + ") - device detached or driver stopped?");
    }
    return false;
}

void UsbHidBackend::status() {
    const double now = static_cast<double>(GetTickCount64()) / 1000.0;
    const double dt = now - status_ts_;
    if (dt < 3.0) return;
    const double rate = dt > 0 ? static_cast<double>(emit_ok_ - status_ok_mark_) / dt : 0.0;
    status_ok_mark_ = emit_ok_;
    status_ts_ = now;
    opts_.log("[ClarityAim] status: " + std::to_string(static_cast<int>(rate)) +
              " emits/s ok=" + std::to_string(emit_ok_) + " fail=" +
              std::to_string(emit_fail_) + " exc=" + std::to_string(emit_exc_));
}

void UsbHidBackend::move(int dx, int dy) {
    if (dev_ == 0) return;
    std::lock_guard<std::mutex> lock(internals_->lock);
    accx_ += dx;
    accy_ += dy;
    // passthrough is always on: the pump owns emitting
}

void UsbHidBackend::click(std::string_view button) {
    if (dev_ == 0) return;
    const std::uint8_t bit = ca_button_bit(button);
    std::lock_guard<std::mutex> lock(internals_->lock);
    buttons_ |= bit;
    btn_release_[bit] = static_cast<double>(GetTickCount64()) / 1000.0 + 0.018;
}

void UsbHidBackend::click_direct(std::uint8_t bit) {
    {
        std::lock_guard<std::mutex> lock(internals_->lock);
        buttons_ |= bit;
    }
    emit(0, 0, buttons_);
    opts_.sleep(0.018);
    {
        std::lock_guard<std::mutex> lock(internals_->lock);
        buttons_ &= static_cast<std::uint8_t>(~bit);
    }
    emit(0, 0, buttons_);
}

// raw-input relay thread
bool UsbHidBackend::is_our_device(void* device) {
    if (device == nullptr) return true;          // injected / synthetic
    auto& cache = internals_->ignore;
    const auto it = cache.find(static_cast<HANDLE>(device));
    if (it != cache.end()) return it->second;
    const bool ours = is_our_device_path(device_name(static_cast<HANDLE>(device)), vid_, pid_);
    cache[static_cast<HANDLE>(device)] = ours;
    return ours;
}

void UsbHidBackend::handle_raw(std::uintptr_t lparam) {
    alignas(RAWINPUT) std::uint8_t buf[sizeof(RAWINPUT)]{};
    UINT size = sizeof(RAWINPUT);
    const UINT got = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), kRidInput, buf, &size,
                                     sizeof(RAWINPUTHEADER));
    if (got == 0 || got == static_cast<UINT>(-1)) return;

    auto* ri = reinterpret_cast<RAWINPUT*>(buf);
    if (ri->header.dwType != kRimTypeMouse) return;
    if (is_our_device(ri->header.hDevice)) return;

    const USHORT flags = ri->data.mouse.usButtonFlags;
    if (!(ri->data.mouse.usFlags & kMouseMoveAbsolute)) {
        internals_->dx += ri->data.mouse.lLastX;
        internals_->dy += ri->data.mouse.lLastY;
    }
    if (flags == 0) return;

    int state = internals_->buttons.load();
    const auto apply = [&state](USHORT flag, int bit, bool down) {
        if (!flag) return;
        if (down) {
            state |= bit;
        } else {
            state &= ~bit;
        }
    };
    apply(RI_MOUSE_LEFT_BUTTON_DOWN, 0x01, true);
    apply(RI_MOUSE_LEFT_BUTTON_UP, 0x01, false);
    apply(RI_MOUSE_RIGHT_BUTTON_DOWN, 0x02, true);
    apply(RI_MOUSE_RIGHT_BUTTON_UP, 0x02, false);
    apply(RI_MOUSE_MIDDLE_BUTTON_DOWN, 0x04, true);
    apply(RI_MOUSE_MIDDLE_BUTTON_UP, 0x04, false);
    apply(RI_MOUSE_BUTTON_4_DOWN, 0x08, true);
    apply(RI_MOUSE_BUTTON_4_UP, 0x08, false);
    apply(RI_MOUSE_BUTTON_5_DOWN, 0x10, true);
    apply(RI_MOUSE_BUTTON_5_UP, 0x10, false);
    if (flags & RI_MOUSE_WHEEL) {
        internals_->wheel += static_cast<short>(ri->data.mouse.usButtonData) / 120;
    }
    internals_->buttons = state;
}

LRESULT CALLBACK UsbHidBackend::relay_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kMsgInput) {
        auto* self = reinterpret_cast<UsbHidBackend*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) self->handle_raw(static_cast<std::uintptr_t>(lp));
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void UsbHidBackend::relay_loop() {
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &UsbHidBackend::relay_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = "ClarityAimRawInput";
    RegisterClassExA(&wc);

    HWND hwnd = CreateWindowExA(0, "ClarityAimRawInput", "ClarityAimRawInput", 0, 0, 0, 0, 0,
                                reinterpret_cast<HWND>(kHwndMessage), nullptr, wc.hInstance,
                                nullptr);
    if (hwnd == nullptr) {
        opts_.log("[ClarityAim] relay ERROR: CreateWindow failed - passthrough off");
        return;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    internals_->hwnd = hwnd;

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = kRidevInputSink;
    rid.hwndTarget = hwnd;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        opts_.log("[ClarityAim] relay ERROR: RegisterRawInputDevices failed - passthrough off");
        DestroyWindow(hwnd);
        return;
    }
    opts_.log("[ClarityAim] relay: capturing physical mouse via raw input");

    MSG msg{};
    while (internals_->running && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == kMsgInput) {
            handle_raw(static_cast<std::uintptr_t>(msg.lParam));
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    rid.dwFlags = kRidevRemove;
    rid.hwndTarget = nullptr;
    RegisterRawInputDevices(&rid, 1, sizeof(rid));
    DestroyWindow(hwnd);
    opts_.log("[ClarityAim] relay stopped");
}

void UsbHidBackend::start_passthrough() {
    timeBeginPeriod(1);
    internals_->running = true;
    internals_->thread = CreateThread(
        nullptr, 0,
        [](LPVOID param) -> DWORD {
            auto* self = static_cast<UsbHidBackend*>(param);
            self->relay_loop();
            return 0;
        },
        this, 0, &internals_->thread_id);
    pump_run_ = true;
    std::thread([this] { pump_loop(); }).detach();
    opts_.log("[ClarityAim] passthrough: relay + 1 kHz merge pump started");
}

void UsbHidBackend::pump_loop() {
    constexpr double kPeriod = 0.001;
    long long last_btn = -1;
    while (pump_run_) {
        const double t0 = static_cast<double>(GetTickCount64()) / 1000.0;
        const int pdx = internals_->dx.exchange(0);
        const int pdy = internals_->dy.exchange(0);
        const int pwheel = internals_->wheel.exchange(0);
        const int pbtn = internals_->buttons.exchange(0);

        int idx = 0;
        int idy = 0;
        int buttons = 0;
        {
            std::lock_guard<std::mutex> lock(internals_->lock);
            accx_ += pdx;
            accy_ += pdy;
            idx = static_cast<int>(accx_);
            idy = static_cast<int>(accy_);
            accx_ -= idx;
            accy_ -= idy;
            if (!btn_release_.empty()) {
                const double now = static_cast<double>(GetTickCount64()) / 1000.0;
                for (auto it = btn_release_.begin(); it != btn_release_.end();) {
                    if (now >= it->second) {
                        buttons_ &= static_cast<std::uint8_t>(~it->first);
                        it = btn_release_.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            buttons = (pbtn | buttons_) & 0xFF;
        }
        if (idx || idy || pwheel || buttons != last_btn) {
            emit(idx, idy, buttons, pwheel);
            last_btn = buttons;
        }
        status();
        const double dt = static_cast<double>(GetTickCount64()) / 1000.0 - t0;
        if (dt < kPeriod) opts_.sleep(kPeriod - dt);
    }
}

void UsbHidBackend::reset() { teardown(); }

void UsbHidBackend::teardown() {
    if (closed_) return;
    closed_ = true;
    pump_run_ = false;
    if (internals_) internals_->running = false;
    if (internals_ && internals_->thread) {
        WaitForSingleObject(internals_->thread, 500);
        CloseHandle(internals_->thread);
        internals_->thread = nullptr;
    }
    timeEndPeriod(1);
    if (dll_) {
        if (dev_ != 0) (void)dll_->RemoveMouseDevice(dev_);
        if (server_ != 0 && bus_ != 0) (void)dll_->RemoveUSBBus(server_, bus_);
        if (server_ != 0) (void)dll_->CloseUSBServer(server_);
    }
    dev_ = 0;
    bus_ = 0;
    server_ = 0;
    opts_.log("[ClarityAim] closed (device + server torn down)");
}

bool UsbHidBackend::is_available() { return dev_ != 0; }

}  // namespace clarity::payload::input
