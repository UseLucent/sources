#include "core/config.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace clarity::core {
namespace {

// offset of a member within Config, computed at namespace scope (avoids UB-ish tricks)
template <typename T>
std::size_t offset_of(T Config::* member) {
    static const Config* probe = reinterpret_cast<const Config*>(0x1000);
    return reinterpret_cast<std::size_t>(&(probe->*member)) - 0x1000;
}

// python bool(x): numbers non-zero, non-empty strings, bool as-is, null is False.
// No exception path - bool() never raises.
bool python_truthy(const nlohmann::json& v) {
    switch (v.type()) {
        case nlohmann::json::value_t::null: return false;
        case nlohmann::json::value_t::boolean: return v.get<bool>();
        case nlohmann::json::value_t::number_integer:
        case nlohmann::json::value_t::number_unsigned: return v.get<std::int64_t>() != 0;
        case nlohmann::json::value_t::number_float: return v.get<double>() != 0.0;
        case nlohmann::json::value_t::string: return !v.get_ref<const std::string&>().empty();
        // objects/arrays have no python analogue in this config; treat non-empty as true
        case nlohmann::json::value_t::array: return !v.empty();
        case nlohmann::json::value_t::object: return !v.empty();
        default: return false;
    }
}

// python int(str) accepts surrounding whitespace and a sign, base 10, no decimals
std::optional<std::int64_t> parse_int_string(const std::string& raw) {
    const char* p = raw.c_str();
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    const char* end = p + std::strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\n' || end[-1] == '\r')) --end;
    if (p == end) return std::nullopt;
    std::string trimmed(p, end);
    try {
        std::size_t used = 0;
        const auto value = std::stoll(trimmed, &used, 10);
        if (used != trimmed.size()) return std::nullopt;   // "1.5" is not int() in python
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<double> parse_float_string(const std::string& raw) {
    try {
        std::size_t used = 0;
        const double value = std::stod(raw, &used);
        // python float() tolerates trailing whitespace only
        while (used < raw.size() && (raw[used] == ' ' || raw[used] == '\t' ||
                                     raw[used] == '\n' || raw[used] == '\r')) {
            ++used;
        }
        if (used != raw.size()) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

}  // namespace

const std::vector<FieldSpec>& field_specs() {
    static const std::vector<FieldSpec> specs = {
        {"fov_size", FieldKind::Int, offset_of(&Config::fov_size)},
        {"capture_fps", FieldKind::Int, offset_of(&Config::capture_fps)},
        {"capture_backend", FieldKind::Str, offset_of(&Config::capture_backend)},
        {"model_path", FieldKind::Str, offset_of(&Config::model_path)},
        {"confidence_threshold", FieldKind::Float, offset_of(&Config::confidence_threshold)},
        {"nms_threshold", FieldKind::Float, offset_of(&Config::nms_threshold)},
        {"inference_device", FieldKind::Str, offset_of(&Config::inference_device)},

        {"aim_enabled", FieldKind::Bool, offset_of(&Config::aim_enabled)},
        {"aim_hotkey", FieldKind::Str, offset_of(&Config::aim_hotkey)},
        {"aim_bone", FieldKind::Str, offset_of(&Config::aim_bone)},
        {"custom_offset", FieldKind::Float, offset_of(&Config::custom_offset)},
        {"regular_fov", FieldKind::Float, offset_of(&Config::regular_fov)},
        {"ads_fov", FieldKind::Float, offset_of(&Config::ads_fov)},
        {"regular_strength", FieldKind::Float, offset_of(&Config::regular_strength)},
        {"ads_strength", FieldKind::Float, offset_of(&Config::ads_strength)},
        {"smoothing", FieldKind::Int, offset_of(&Config::smoothing)},
        {"deadzone_x", FieldKind::Float, offset_of(&Config::deadzone_x)},
        {"deadzone_y", FieldKind::Float, offset_of(&Config::deadzone_y)},
        {"micro_zone", FieldKind::Float, offset_of(&Config::micro_zone)},
        {"micro_gain", FieldKind::Float, offset_of(&Config::micro_gain)},
        {"response_curve", FieldKind::Float, offset_of(&Config::response_curve)},
        {"aim_path", FieldKind::Str, offset_of(&Config::aim_path)},

        {"trigger_enabled", FieldKind::Bool, offset_of(&Config::trigger_enabled)},
        {"trigger_hotkey", FieldKind::Str, offset_of(&Config::trigger_hotkey)},
        {"trigger_mode", FieldKind::Str, offset_of(&Config::trigger_mode)},
        {"trigger_settle_ms", FieldKind::Float, offset_of(&Config::trigger_settle_ms)},
        {"trigger_pump_ms", FieldKind::Float, offset_of(&Config::trigger_pump_ms)},

        {"input_backend", FieldKind::Str, offset_of(&Config::input_backend)},
        {"ds4_rewasd_ip", FieldKind::Str, offset_of(&Config::ds4_rewasd_ip)},
        {"ds4_rewasd_port", FieldKind::Int, offset_of(&Config::ds4_rewasd_port)},
        {"ds4_passthrough", FieldKind::Bool, offset_of(&Config::ds4_passthrough)},
        {"ds4_pass_index", FieldKind::Int, offset_of(&Config::ds4_pass_index)},
        {"ds4_sensitivity", FieldKind::Float, offset_of(&Config::ds4_sensitivity)},
        {"makcu_port", FieldKind::Str, offset_of(&Config::makcu_port)},
        {"arduino_port", FieldKind::Str, offset_of(&Config::arduino_port)},
        {"rp2040_port", FieldKind::Str, offset_of(&Config::rp2040_port)},

        {"overlay_enabled", FieldKind::Bool, offset_of(&Config::overlay_enabled)},
        {"draw_fov", FieldKind::Bool, offset_of(&Config::draw_fov)},
        {"draw_boxes", FieldKind::Bool, offset_of(&Config::draw_boxes)},
        {"draw_tracers", FieldKind::Bool, offset_of(&Config::draw_tracers)},
        {"overlay_fps", FieldKind::Int, offset_of(&Config::overlay_fps)},
        {"ignore_own_player", FieldKind::Bool, offset_of(&Config::ignore_own_player)},
        {"streamproof", FieldKind::Bool, offset_of(&Config::streamproof)},
        {"panic_key", FieldKind::Str, offset_of(&Config::panic_key)},
        {"menu_key", FieldKind::Str, offset_of(&Config::menu_key)},
        {"fov_outlines", FieldKind::Bool, offset_of(&Config::fov_outlines)},
        {"fov_color", FieldKind::Str, offset_of(&Config::fov_color)},
        {"crosshair_enabled", FieldKind::Bool, offset_of(&Config::crosshair_enabled)},
        {"crosshair_size", FieldKind::Int, offset_of(&Config::crosshair_size)},
        {"crosshair_color", FieldKind::Str, offset_of(&Config::crosshair_color)},
        {"boxes_corner", FieldKind::Bool, offset_of(&Config::boxes_corner)},
        {"boxes_outlines", FieldKind::Bool, offset_of(&Config::boxes_outlines)},
        {"boxes_color", FieldKind::Str, offset_of(&Config::boxes_color)},
        {"tracers_from", FieldKind::Str, offset_of(&Config::tracers_from)},
        {"tracers_to", FieldKind::Str, offset_of(&Config::tracers_to)},
        {"tracers_outlines", FieldKind::Bool, offset_of(&Config::tracers_outlines)},
        {"tracers_color", FieldKind::Str, offset_of(&Config::tracers_color)},

        {"keyauth_url", FieldKind::Str, offset_of(&Config::keyauth_url)},
        {"keyauth_appname", FieldKind::Str, offset_of(&Config::keyauth_appname)},
        {"keyauth_ownerid", FieldKind::Str, offset_of(&Config::keyauth_ownerid)},
    };
    return specs;
}

// --- coercion ---------------------------------------------------------------

std::optional<bool> coerce_bool(const nlohmann::json& v) { return python_truthy(v); }

std::optional<std::int64_t> coerce_int(const nlohmann::json& v) {
    switch (v.type()) {
        case nlohmann::json::value_t::boolean: return v.get<bool>() ? 1 : 0;
        case nlohmann::json::value_t::number_integer:
        case nlohmann::json::value_t::number_unsigned: return v.get<std::int64_t>();
        case nlohmann::json::value_t::number_float:
            // python int(float) truncates toward zero
            return static_cast<std::int64_t>(v.get<double>());
        case nlohmann::json::value_t::string: return parse_int_string(v.get_ref<const std::string&>());
        default: return std::nullopt;    // null, array, object
    }
}

std::optional<double> coerce_float(const nlohmann::json& v) {
    switch (v.type()) {
        case nlohmann::json::value_t::boolean: return v.get<bool>() ? 1.0 : 0.0;
        case nlohmann::json::value_t::number_integer:
        case nlohmann::json::value_t::number_unsigned:
            return static_cast<double>(v.get<std::int64_t>());
        case nlohmann::json::value_t::number_float: return v.get<double>();
        case nlohmann::json::value_t::string: return parse_float_string(v.get_ref<const std::string&>());
        default: return std::nullopt;
    }
}

// python sets the raw value for str fields - no str() conversion, so a number assigned
// to a str field stays a number in the attribute (asdict then serialises it as one)
std::optional<std::string> coerce_str(const nlohmann::json& v) {
    switch (v.type()) {
        case nlohmann::json::value_t::string: return v.get<std::string>();
        case nlohmann::json::value_t::boolean: return v.get<bool>() ? "True" : "False";
        case nlohmann::json::value_t::number_integer:
        case nlohmann::json::value_t::number_unsigned:
            return std::to_string(v.get<std::int64_t>());
        case nlohmann::json::value_t::number_float: {
            const double d = v.get<double>();
            if (std::floor(d) == d) {
                return std::to_string(static_cast<std::int64_t>(d)) + ".0";
            }
            return std::to_string(d);
        }
        default: return std::nullopt;
    }
}

nlohmann::json Config::field(std::string_view name) const {
    return clarity::core::field(*this, name);
}

nlohmann::json field(const Config& c, std::string_view name) {
    for (const auto& spec : field_specs()) {
        if (spec.name == name) return field_to_json(c, spec);
    }
    return nullptr;
}

nlohmann::json field_to_json(const Config& c, const FieldSpec& f) {
    const auto* base = reinterpret_cast<const std::uint8_t*>(&c) + f.offset;
    switch (f.kind) {
        case FieldKind::Bool: return *reinterpret_cast<const bool*>(base);
        case FieldKind::Int: return *reinterpret_cast<const int*>(base);
        case FieldKind::Float: return *reinterpret_cast<const double*>(base);
        case FieldKind::Str: return *reinterpret_cast<const std::string*>(base);
    }
    return nullptr;
}

// --- manager ----------------------------------------------------------------

ConfigManager::ConfigManager(std::filesystem::path path) : path_(std::move(path)) {
    reload();
}

void ConfigManager::apply(const nlohmann::json& data) {
    std::lock_guard<std::mutex> guard(lock_);
    apply_locked(data);
}

void ConfigManager::apply_locked(const nlohmann::json& data) {
    if (!data.is_object()) return;

    for (const auto& f : field_specs()) {
        const auto it = data.find(f.name);
        if (it == data.end()) continue;          // missing -> keep default
        auto* base = reinterpret_cast<std::uint8_t*>(&config_) + f.offset;

        bool ok = true;
        switch (f.kind) {
            case FieldKind::Bool: {
                const auto v = coerce_bool(*it);
                if (v) *reinterpret_cast<bool*>(base) = *v; else ok = false;
                break;
            }
            case FieldKind::Int: {
                const auto v = coerce_int(*it);
                if (v) *reinterpret_cast<int*>(base) = static_cast<int>(*v); else ok = false;
                break;
            }
            case FieldKind::Float: {
                const auto v = coerce_float(*it);
                if (v) *reinterpret_cast<double*>(base) = *v; else ok = false;
                break;
            }
            case FieldKind::Str: {
                const auto v = coerce_str(*it);
                if (v) *reinterpret_cast<std::string*>(base) = *v; else ok = false;
                break;
            }
        }

        if (!ok) {
            // oracle prints and keeps the default; the field is left untouched
            std::string msg = "[Config] Bad value for " + std::string(f.name) + ": " + it->dump();
            last_errors_.push_back(msg);
            if (log_) log_(msg);
        }
    }
}

void ConfigManager::save() const {
    std::lock_guard<std::mutex> guard(lock_);
    nlohmann::json out = nlohmann::json::object();
    for (const auto& f : field_specs()) {
        out[std::string(f.name)] = field_to_json(config_, f);
    }

    std::ofstream file(path_, std::ios::binary | std::ios::trunc);
    if (!file) {
        if (log_) log_("[Config] save failed: " + path_.string());
        return;
    }
    // python json.dump(..., indent=2) - nlohmann's default 2-space indent matches, and
    // ensure_ascii=false keeps non-ascii paths readable the same way
    file << out.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
}

void ConfigManager::reload() {
    std::lock_guard<std::mutex> guard(lock_);
    last_errors_.clear();
    if (!std::filesystem::exists(path_)) return;
    try {
        std::ifstream file(path_, std::ios::binary);
        if (!file) return;
        apply_locked(nlohmann::json::parse(file));
    } catch (const std::exception& e) {
        const std::string msg = "[Config] Failed to load " + path_.string() + ": " + e.what();
        last_errors_.push_back(msg);
        if (log_) log_(msg);
    }
}

}  // namespace clarity::core
