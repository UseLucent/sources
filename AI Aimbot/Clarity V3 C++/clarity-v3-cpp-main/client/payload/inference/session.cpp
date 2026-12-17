// windows.h first: onnxruntime_c_api.h defines ORT_API_CALL as `_stdcall` under !_MSC_VER
// and MinGW only defines that spelling in the Windows headers
#include <windows.h>

#ifdef __MINGW32__
// DirectML.h uses SAL annotations (_In_reads_opt_ etc.) that MSVC has built in
#include <sal.h>
#endif

#include "payload/inference/session.h"

#include "core/dxgi.h"
#include "core/model_crypto.h"

// Include order matters under MinGW: onnxruntime_c_api.h defines SAL macros such as
// `_In_reads_opt_` *without parameters*, so DirectML.h must be parsed while the real sal.h
// definitions are still in force. It is header-guarded, so dml_provider_factory.h's own
// include of it becomes a no-op.
#ifdef __MINGW32__
#include <DirectML.h>
#endif

#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace clarity::payload::inference {
namespace {

void default_log(const std::string& line) { std::printf("%s\n", line.c_str()); }

}  // namespace

std::size_t Outputs::rows() const {
    if (shape.size() == 3) return static_cast<std::size_t>(shape[1]);
    if (shape.size() == 2) return static_cast<std::size_t>(shape[0]);
    return 0;
}

std::size_t Outputs::cols() const {
    if (shape.size() == 3) return static_cast<std::size_t>(shape[2]);
    if (shape.size() == 2) return static_cast<std::size_t>(shape[1]);
    return 0;
}

struct Inference::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "clarity"};
    Ort::Session session{nullptr};
    Ort::MemoryInfo memory{nullptr};
};

Inference::Inference(std::filesystem::path model_path, int input_size, Options options)
    : model_path_(std::move(model_path)), input_size_(input_size), opts_(std::move(options)) {
    if (!opts_.log) opts_.log = &default_log;
    impl_ = std::make_unique<Impl>();
    impl_->memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    load();
}

Inference::Inference() = default;

Inference::~Inference() = default;

void Inference::load() {
    // decrypted in memory; the encrypted file never becomes a plaintext .onnx on disk
    auto model_data = core::decrypt_model_file(model_path_);

    Ort::SessionOptions options;
    options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    options.SetIntraOpNumThreads(1);

    const auto available = Ort::GetAvailableProviders();

    auto has = [&available](const char* name) {
        return std::find(available.begin(), available.end(), name) != available.end();
    };

    // provider chain: DML best adapter, other ordinals, then CPU (oracle :1307-1319)
    std::vector<std::string> attempts;

    if (opts_.preferred_device != "cpu" && has("DmlExecutionProvider")) {
        const auto pick = core::pick_dml_adapter();
        opts_.log("[Inference] DirectML adapter pick: #" + std::to_string(pick.index) + " " +
                  pick.name);
        attempts.push_back("dml:" + std::to_string(pick.index));
        for (int alt : {0, 1}) {
            if (alt != pick.index) attempts.push_back("dml:" + std::to_string(alt));
        }
    }
    attempts.push_back("cpu");

    for (const auto& attempt : attempts) {
        try {
            if (attempt.rfind("dml:", 0) == 0) {
                const int device = std::stoi(attempt.substr(4));
                Ort::ThrowOnError(
                    OrtSessionOptionsAppendExecutionProvider_DML(options, device));
                impl_->session = Ort::Session(impl_->env, model_data.data(),
                                              model_data.size(), options);
                active_provider_ = "DmlExecutionProvider";
            } else {
                impl_->session = Ort::Session(impl_->env, model_data.data(),
                                              model_data.size(), options);
                active_provider_ = "CPUExecutionProvider";
            }
            opts_.log("[Inference] ONNX session OK on " + active_provider_);
            break;
        } catch (const std::exception& e) {
            opts_.log("[Inference] Provider " + attempt + " unavailable: " + e.what());
            impl_->session = Ort::Session{nullptr};
        }
    }

    if (!impl_->session) throw std::runtime_error("No compatible ONNX provider found");

    if (active_provider_ == "CPUExecutionProvider") {
        opts_.log("[Inference] WARNING: running on CPU - GPU/DirectML unavailable, expect "
                  "very low FPS");
        if (opts_.on_cpu_fallback) opts_.on_cpu_fallback();
    }

    Ort::AllocatorWithDefaultOptions allocator;
    auto input_name = impl_->session.GetInputNameAllocated(0, allocator);
    input_name_ = input_name.get();

    // ORT requires the outputs to be named explicitly on Run()
    const std::size_t output_count = impl_->session.GetOutputCount();
    output_names_.reserve(output_count);
    for (std::size_t i = 0; i < output_count; ++i) {
        auto name = impl_->session.GetOutputNameAllocated(i, allocator);
        output_names_.emplace_back(name.get());
    }
    output_cstrs_.reserve(output_names_.size());
    for (const auto& n : output_names_) output_cstrs_.push_back(n.c_str());

    const auto shape = impl_->session.GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape();
    // [1, 3, h, w]
    model_h_ = shape.size() >= 3 && shape[2] > 0 ? static_cast<int>(shape[2]) : input_size_;
    model_w_ = shape.size() >= 4 && shape[3] > 0 ? static_cast<int>(shape[3]) : input_size_;

    input_buf_.assign(static_cast<std::size_t>(model_w_) * model_h_ * 3, 0.0f);
    const std::array<std::int64_t, 4> input_shape{1, 3, model_h_, model_w_};

    // warmup: first runs compile shaders and allocate workspaces (oracle :1361-1367)
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < opts_.warmup_runs; ++i) {
        auto tensor = Ort::Value::CreateTensor<float>(
            impl_->memory, input_buf_.data(), input_buf_.size(), input_shape.data(),
            input_shape.size());
        const char* names[] = {input_name_.c_str()};
        (void)impl_->session.Run(Ort::RunOptions{nullptr}, names, &tensor, 1,
                                 output_cstrs_.data(), output_cstrs_.size());
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - begin)
                        .count();
    opts_.log("[Inference] warmup: " + std::to_string(opts_.warmup_runs) + " runs in " +
              std::to_string(ms) + " ms");
}

std::optional<Outputs> Inference::run(const capture::Frame& frame) {
    if (!impl_->session) return std::nullopt;

    preprocess(frame, model_w_, model_h_, input_buf_.data());

    const std::array<std::int64_t, 4> input_shape{1, 3, model_h_, model_w_};
    auto tensor = Ort::Value::CreateTensor<float>(impl_->memory, input_buf_.data(),
                                                  input_buf_.size(), input_shape.data(),
                                                  input_shape.size());
    const char* input_names[] = {input_name_.c_str()};

    auto results = impl_->session.Run(Ort::RunOptions{nullptr}, input_names, &tensor, 1,
                                      output_cstrs_.data(), output_cstrs_.size());
    if (results.empty()) return std::nullopt;

    auto& first = results.front();
    const auto info = first.GetTensorTypeAndShapeInfo();
    Outputs out;
    out.shape = info.GetShape();

    const std::size_t count = info.GetElementCount();
    out.data.resize(count);
    std::copy_n(first.GetTensorData<float>(), count, out.data.begin());
    return out;
}

}  // namespace clarity::payload::inference
