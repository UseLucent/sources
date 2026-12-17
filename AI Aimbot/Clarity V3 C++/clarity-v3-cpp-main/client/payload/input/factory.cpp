#include "payload/input/factory.h"

#include "core/config.h"
#include "payload/input/rawhid.h"
#include "payload/input/sendinput.h"
#include "payload/input/serial.h"
#include "payload/input/udp_vpad.h"
#include "payload/input/usb_hid.h"

#include <string>
#include <utility>

namespace clarity::payload::input {

std::unique_ptr<InputBackend> create_input_backend(std::string_view name,
                                                   const clarity::core::Config& cfg,
                                                   LogFn log) {
    // 2350 spellings fold onto rp2040 before the switch
    const std::string id(canonical_backend_name(name));

    if (id == "sendinput") return std::make_unique<SendInputBackend>();
    if (id == "ds4_rewasd") {
        return std::make_unique<UdpVpadBackend>(cfg.ds4_rewasd_ip, cfg.ds4_rewasd_port);
    }
    if (id == "makcu") return std::make_unique<MakcuBackend>(cfg.makcu_port);
    if (id == "arduino") return std::make_unique<ArduinoBackend>(cfg.arduino_port);
    // V2.2: RP2040/RP2350 use the raw-HID transport, not the serial one (D16)
    if (id == "rp2040") return std::make_unique<RawHidBackend>();
    if (id == "clarityaim") {
        UsbHidBackend::Options options;
        if (log) options.log = std::move(log);
        return std::make_unique<UsbHidBackend>(std::move(options));
    }
    // unknown name: oracle BACKENDS miss -> SendInput
    return std::make_unique<SendInputBackend>();
}

}  // namespace clarity::payload::input
