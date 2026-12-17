#include "payload/input/serial.h"

#include <windows.h>

#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace clarity::payload::input {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                      nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

class Win32SerialPort final : public SerialPort {
public:
    Win32SerialPort(const std::string& port, int baudrate) {
        // pyserial opens "\\.\COMx"; same form here so COM10+ works
        const std::wstring path = L"\\\\.\\" + widen(port);
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            throw std::runtime_error("cannot open " + port + " (err " +
                                     std::to_string(GetLastError()) + ")");
        }

        DCB dcb{};
        dcb.DCBlength = sizeof(DCB);
        if (!GetCommState(handle_, &dcb)) {
            close();
            throw std::runtime_error("GetCommState failed");
        }
        dcb.BaudRate = static_cast<DWORD>(baudrate);
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE;
        if (!SetCommState(handle_, &dcb)) {
            close();
            throw std::runtime_error("SetCommState failed");
        }

        // pyserial defaults: timeout=0.001, write_timeout=0.001
        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = 1;
        timeouts.ReadTotalTimeoutMultiplier = 0;
        timeouts.ReadTotalTimeoutConstant = 1;
        timeouts.WriteTotalTimeoutMultiplier = 0;
        timeouts.WriteTotalTimeoutConstant = 1;
        SetCommTimeouts(handle_, &timeouts);

        PurgeComm(handle_, PURGE_RXCLEAR);   // oracle reset_input_buffer()
    }

    ~Win32SerialPort() override { close(); }

    bool write(std::span<const std::uint8_t> bytes) override {
        if (!is_open()) return false;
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

}  // namespace

std::unique_ptr<SerialPort> open_win32_serial(const std::string& port, int baudrate) {
    return std::make_unique<Win32SerialPort>(port, baudrate);
}

// oracle __init__ (:457-462) - the port opens during construction
SerialBackend::SerialBackend(std::string port, int baudrate, PortFactory factory, LogFn log)
    : port_name_(std::move(port)),
      baudrate_(baudrate),
      factory_(factory ? std::move(factory) : &open_win32_serial),
      log_(log ? std::move(log) : &default_log) {
    connect();
}

// oracle _connect (:464-471): failure logs "[Serial] Failed to open <port>: ..." and
// leaves the backend unavailable. The 100 ms settle sleep is kept.
void SerialBackend::connect() {
    try {
        port_ = factory_(port_name_, baudrate_);
        Sleep(100);                       // oracle time.sleep(0.1)
    } catch (const std::exception& e) {
        log_("[Serial] Failed to open " + port_name_ + ": " + e.what());
        port_.reset();
    }
}

bool SerialBackend::send(std::span<const std::uint8_t> bytes, const char* what) {
    if (!is_available()) return false;
    try {
        if (!port_->write(bytes)) {
            log_("[" + tag_ + "] " + what + " error: write failed");
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        log_("[" + tag_ + "] " + what + " error: " + e.what());
        return false;
    } catch (...) {
        log_("[" + tag_ + "] " + what + " error: unknown");
        return false;
    }
}

// oracle SerialBackend.move raises NotImplementedError; no concrete backend leaves the
// base version, so a no-op is equivalent for callers.
void SerialBackend::move(int, int) {}

void SerialBackend::click(std::string_view) {}   // oracle :476-477

// oracle reset (:479-483)
void SerialBackend::reset() {
    if (port_ && port_->is_open()) {
        port_->close();
        port_.reset();
    }
}

// oracle is_available (:485-486)
bool SerialBackend::is_available() { return port_ != nullptr && port_->is_open(); }

std::string_view canonical_backend_name(std::string_view name) {
    if (name == "rp2350" || name == "rp2040_2350" || name == "rp2040-2350") return "rp2040";
    return name;
}

// --- Makcu (oracle :489-503) ------------------------------------------------
MakcuBackend::MakcuBackend(std::string port, PortFactory factory, LogFn log)
    : SerialBackend(std::move(port), 115200, std::move(factory), std::move(log)) {
    set_tag("Makcu");
}

void MakcuBackend::move(int dx, int dy) {
    const std::string text = "M " + std::to_string(dx) + " " + std::to_string(dy) + "\n";
    send(std::span<const std::uint8_t>(
             reinterpret_cast<const std::uint8_t*>(text.data()), text.size()),
         "Move");
}

void MakcuBackend::click(std::string_view) {
    static const std::string packet = "C 1\n";
    send(std::span<const std::uint8_t>(
             reinterpret_cast<const std::uint8_t*>(packet.data()), packet.size()),
         "Click");
}

// --- Arduino (oracle :505-513) ----------------------------------------------
ArduinoBackend::ArduinoBackend(std::string port, PortFactory factory, LogFn log)
    : SerialBackend(std::move(port), 115200, std::move(factory), std::move(log)) {
    set_tag("Arduino");
}

void ArduinoBackend::move(int dx, int dy) {
    // 0xAA then little-endian int16 dx, dy (oracle :510)
    const std::uint8_t packet[5] = {
        0xAA,
        static_cast<std::uint8_t>(dx & 0xFF),
        static_cast<std::uint8_t>((dx >> 8) & 0xFF),
        static_cast<std::uint8_t>(dy & 0xFF),
        static_cast<std::uint8_t>((dy >> 8) & 0xFF),
    };
    send(std::span<const std::uint8_t>(packet, sizeof(packet)), "Move");
}

// --- RP2040/RP2350 (oracle :515-523) -----------------------------------------
RP2040Backend::RP2040Backend(std::string port, PortFactory factory, LogFn log)
    : SerialBackend(std::move(port), 115200, std::move(factory), std::move(log)) {
    set_tag("RP2040");
}

void RP2040Backend::move(int dx, int dy) {
    const std::string text = std::to_string(dx) + "," + std::to_string(dy) + "\n";
    send(std::span<const std::uint8_t>(
             reinterpret_cast<const std::uint8_t*>(text.data()), text.size()),
         "Move");
}

}  // namespace clarity::payload::input
