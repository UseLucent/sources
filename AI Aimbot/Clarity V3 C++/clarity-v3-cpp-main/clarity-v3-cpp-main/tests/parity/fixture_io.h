#pragma once
// Reader for the parity fixture container (see docs/PARITY.md "Fixture format").
//
// Test-only. Fixtures are written exclusively by tools/oracle_dump.py from the pinned
// oracle commit - if a fixture looks wrong, fix the dumper, not the fixture.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace clarity::fixture {

struct Header {
    std::string name;
    std::string kind;           // f32[] | f64[] | i32[] | bytes | decisions | json
    std::string dtype;
    std::string note;
    std::string oracle_commit;
    std::vector<std::size_t> shape;
    double tolerance = 0.0;
    std::size_t payload_bytes = 0;

    // number of logical rows for an array kind (shape[0], else 1)
    std::size_t rows() const { return shape.empty() ? 1 : shape[0]; }
    std::size_t width() const { return shape.size() < 2 ? 1 : shape[1]; }
};

// Fixtures live next to the test exe's working directory (tests/parity/fixtures).
std::filesystem::path dir();
std::filesystem::path path_for(const std::string& name, const char* ext);

Header load_header(const std::string& name);

// Payload readers - throw std::runtime_error with a useful message on mismatch.
std::vector<double> load_f64(const std::string& name);
std::vector<float>  load_f32(const std::string& name);
std::vector<std::int32_t> load_i32(const std::string& name);
std::string         load_text(const std::string& name);

void require(const Header& h, const char* kind);

}  // namespace clarity::fixture
