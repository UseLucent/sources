#pragma once
// Port of Config / ConfigManager (oracle main.py:139-255).
//
// Parity requirements, all deliberate:
//   * identical field NAMES, TYPES and DEFAULTS (D10 - a user can swap the exe over a
//     python install and A/B on the same settings file)
//   * identical coercion on load: truthy -> bool, truncate -> int, parse -> float,
//     un-coercible keeps the default and is reported instead of aborting the load
//   * unknown keys ignored, missing keys keep defaults
//   * same save shape (all fields, indent 2) written in the dataclass field order
//
// The field table is data-driven so `config_defaults` / `config_coerce` fixtures can be
// asserted generically rather than with 59 hand-written cases - and so the future
// settings UI can enumerate fields without another list to keep in sync.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace clarity::core {

enum class FieldKind : std::uint8_t { Bool, Int, Float, Str };

struct Config {
    // --- capture / model ---------------------------------------------------
    int fov_size = 480;
    int capture_fps = 144;
    std::string capture_backend = "bettercam";
    std::string model_path = "extra/fortnite.onnx";
    double confidence_threshold = 0.40;
    double nms_threshold = 0.45;
    std::string inference_device = "auto";

    // --- aim ---------------------------------------------------------------
    bool aim_enabled = true;
    std::string aim_hotkey = "capslock";
    std::string aim_bone = "head";
    double custom_offset = 0.10;
    double regular_fov = 160.0;
    double ads_fov = 80.0;
    double regular_strength = 0.50;
    double ads_strength = 0.70;
    int smoothing = 50;
    double deadzone_x = 3.0;
    double deadzone_y = 3.0;
    double micro_zone = 8.0;
    double micro_gain = 0.25;
    double response_curve = 1.15;
    // C++-only for now (D18): smooth = oracle parity, curve = R1 jittered path
    std::string aim_path = "smooth";

    // --- trigger -----------------------------------------------------------
    bool trigger_enabled = false;
    std::string trigger_hotkey = "shift";
    std::string trigger_mode = "semi";
    double trigger_settle_ms = 55.0;
    double trigger_pump_ms = 150.0;

    // --- input -------------------------------------------------------------
    std::string input_backend = "sendinput";
    std::string ds4_rewasd_ip = "127.0.0.1";
    int ds4_rewasd_port = 12345;
    bool ds4_passthrough = false;
    int ds4_pass_index = 0;
    double ds4_sensitivity = 1.0;
    std::string makcu_port = "COM3";
    std::string arduino_port = "COM3";
    std::string rp2040_port = "COM3";

    // --- overlay / visuals -------------------------------------------------
    bool overlay_enabled = false;
    bool draw_fov = true;
    bool draw_boxes = true;
    bool draw_tracers = false;
    int overlay_fps = 60;
    bool ignore_own_player = false;
    bool streamproof = false;
    std::string panic_key = "none";
    std::string menu_key = "insert";
    bool fov_outlines = false;
    std::string fov_color = "#6B00E8";
    bool crosshair_enabled = false;
    int crosshair_size = 4;
    std::string crosshair_color = "#6B00E8";
    bool boxes_corner = false;
    bool boxes_outlines = true;
    std::string boxes_color = "#6B00E8";
    std::string tracers_from = "center";
    std::string tracers_to = "bone";
    bool tracers_outlines = false;
    std::string tracers_color = "#6B00E8";

    // --- auth (python had these for the old keyauth path) -------------------
    std::string keyauth_url;
    std::string keyauth_appname;
    std::string keyauth_ownerid;

    // value of a field by name (null when unknown); see the free field() helper
    nlohmann::json field(std::string_view name) const;
};

struct FieldSpec {
    std::string_view name;
    FieldKind kind;
    std::size_t offset;
};

// Dataclass field order is part of the on-disk contract - do not reorder.
const std::vector<FieldSpec>& field_specs();

nlohmann::json field_to_json(const Config& c, const FieldSpec& f);

// value of one field by name, or null when the name is unknown
nlohmann::json field(const Config& c, std::string_view name);

class ConfigManager {
public:
    // Mirrors the oracle constructor: reads `path` if it exists, otherwise defaults.
    explicit ConfigManager(std::filesystem::path path = "config.json");

    // oracle _apply(): coercion with per-field failure containment
    void apply(const nlohmann::json& data);

    // same as apply() without taking the lock; caller must already hold it
    void apply_locked(const nlohmann::json& data);

    // oracle save()
    void save() const;

    // oracle update(): apply then persist
    void update(const nlohmann::json& patch) {
        apply(patch);
        save();
    }

    // live object: cheap, but not safe to hold across a concurrent apply()
    Config& get() { return config_; }
    const Config& get() const { return config_; }

    // consistent copy under the lock - use this when reading several fields per frame
    Config snapshot() const {
        std::lock_guard<std::mutex> guard(lock_);
        return config_;
    }

    void reload();

    // diagnostics: coercion failures from the last load/apply, "key: what" per line.
    // The oracle prints these; we keep them so a bad config is visible, not silent.
    const std::vector<std::string>& last_errors() const { return last_errors_; }
    void set_logger(std::function<void(const std::string&)> fn) { log_ = std::move(fn); }

private:
    mutable std::mutex lock_;
    std::filesystem::path path_;
    Config config_;
    std::vector<std::string> last_errors_;
    std::function<void(const std::string&)> log_;
};

// --- coercion helpers, matching python semantics exactly --------------------
// Exposed for testing: these are the risky part, so they are asserted directly.
std::optional<bool> coerce_bool(const nlohmann::json& v);
std::optional<std::int64_t> coerce_int(const nlohmann::json& v);
std::optional<double> coerce_float(const nlohmann::json& v);
std::optional<std::string> coerce_str(const nlohmann::json& v);

// value of one field as json (typed), for generic comparison/serialisation
nlohmann::json field_to_json(const Config& c, const FieldSpec& f);

}  // namespace clarity::core
