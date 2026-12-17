#pragma once
// Port of Inference (oracle main.py:1287-1407): decrypt the model, open an ONNX Runtime
// session on the best available backend, warm it, and run frames through it.
//
// Provider order mirrors the oracle: DirectML on the adapter with the most dedicated VRAM,
// then the other DXGI ordinals, then CPU. A CPU session is a 10-50x slowdown and gets the
// same loud warning the oracle raises.
//
// The model key is hardcoded for now (D17); at C7 the models move behind the session key.

#include "payload/capture/capture.h"
#include "payload/inference/preprocess.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace clarity::payload::inference {

struct Outputs {
    std::vector<std::int64_t> shape;
    std::vector<float> data;

    std::size_t rows() const;
    std::size_t cols() const;
    bool three_dim() const { return shape.size() == 3; }
};

struct Options {
    std::string preferred_device = "auto";   // config value: auto | dml | cuda | cpu
    std::function<void(const std::string&)> log;
    std::function<void()> on_cpu_fallback;   // pops the console alert in production
    int warmup_runs = 3;
};

class Inference {
public:
    // Decrypts `model_path`, builds the session and warms it. Throws on failure; the
    // caller reports and falls back (oracle :2273-2278).
    Inference(std::filesystem::path model_path, int input_size, Options options);
    // for test doubles that override every method the loop touches; defined in the .cpp
    // because Impl is incomplete here
    Inference();
    virtual ~Inference();

    Inference(const Inference&) = delete;
    Inference& operator=(const Inference&) = delete;

    virtual int model_w() const { return model_w_; }
    virtual int model_h() const { return model_h_; }
    virtual std::string active_provider() const { return active_provider_; }

    // Raw first output. nullopt when there is no session.
    virtual std::optional<Outputs> run(const capture::Frame& frame);

private:
    void load();

    std::filesystem::path model_path_;
    int input_size_;
    Options opts_;

    struct Impl;
    std::unique_ptr<Impl> impl_;
    int model_w_ = 0;
    int model_h_ = 0;
    std::vector<float> input_buf_;
    std::string input_name_;
    std::vector<std::string> output_names_;
    std::vector<const char*> output_cstrs_;
    std::string active_provider_;
};

}  // namespace clarity::payload::inference
