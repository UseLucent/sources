#include "parity/fixture_io.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <fstream>
#include <stdexcept>

namespace clarity::fixture {
namespace {

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("fixture missing: " + p.string());
    in.seekg(0, std::ios::end);
    const auto n = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> data(n);
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(n));
    if (!in) throw std::runtime_error("fixture read failed: " + p.string());
    return data;
}

template <typename T>
std::vector<T> read_typed(const std::filesystem::path& p) {
    const auto raw = read_bytes(p);
    if (raw.size() % sizeof(T) != 0) {
        throw std::runtime_error("fixture size not a multiple of element size: " + p.string());
    }
    std::vector<T> out(raw.size() / sizeof(T));
    if (!out.empty()) std::memcpy(out.data(), raw.data(), raw.size());
    return out;
}

}  // namespace

std::filesystem::path dir() {
    return std::filesystem::current_path();
}

std::filesystem::path path_for(const std::string& name, const char* ext) {
    return dir() / (name + ext);
}

Header load_header(const std::string& name) {
    const auto text = [&] {
        std::ifstream in(path_for(name, ".json"));
        if (!in) throw std::runtime_error("fixture header missing: " + name + ".json");
        return std::string(std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>());
    }();

    const auto j = nlohmann::json::parse(text);
    Header h;
    h.name = j.value("name", name);
    h.kind = j.value("kind", "");
    h.dtype = j.value("dtype", "");
    h.note = j.value("note", "");
    h.oracle_commit = j.value("oracle_commit", "unknown");
    h.tolerance = j.value("tolerance", 0.0);
    h.payload_bytes = j.value("payload_bytes", 0u);
    if (j.contains("shape")) {
        for (const auto& v : j["shape"]) h.shape.push_back(v.get<std::size_t>());
    }
    return h;
}

void require(const Header& h, const char* kind) {
    if (h.kind != kind) {
        throw std::runtime_error("fixture '" + h.name + "' is kind '" + h.kind +
                                 "', expected '" + kind + "'");
    }
}

std::vector<double> load_f64(const std::string& name) {
    require(load_header(name), "f64[]");
    return read_typed<double>(path_for(name, ".bin"));
}

std::vector<float> load_f32(const std::string& name) {
    require(load_header(name), "f32[]");
    return read_typed<float>(path_for(name, ".bin"));
}

std::vector<std::int32_t> load_i32(const std::string& name) {
    require(load_header(name), "i32[]");
    return read_typed<std::int32_t>(path_for(name, ".bin"));
}

std::string load_text(const std::string& name) {
    require(load_header(name), "json");
    const auto raw = read_bytes(path_for(name, ".bin"));
    return std::string(raw.begin(), raw.end());
}

}  // namespace clarity::fixture
