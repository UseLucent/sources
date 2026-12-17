#pragma once
// Minimal assertion helper. Deliberately not a framework: zero dependencies, and a
// failing test prints file:line + the values, which is all a port needs.
//
// Also carries the CRT/exception plumbing: a debug abort() otherwise shows a modal
// "Debug Error!" dialog with EMPTY stderr, which is indistinguishable from a hang when
// the test is run from a script. Call check::setup() first thing in main().

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <type_traits>

#ifdef _MSC_VER
#include <crtdbg.h>
#endif

namespace clarity::check {

// unbuffered stdout + CRT reports to stderr + a terminate handler that names the
// exception. Returns nothing; safe to call once at the top of main().
inline void setup() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG);
#endif
    std::set_terminate([] {
        std::fputs("terminate: unhandled exception\n", stderr);
        std::fflush(stderr);
        std::abort();
    });
}

inline int g_failures = 0;
inline int g_checks = 0;

// stringify without dragging in <format>
template <typename T>
inline std::string to_text(const T& v) {
    if constexpr (std::is_same_v<T, std::string>) {
        return v;
    } else if constexpr (std::is_same_v<T, std::string_view>) {
        return std::string(v);
    } else if constexpr (std::is_same_v<T, const char*>) {
        return std::string(v ? v : "(null)");
    } else if constexpr (std::is_same_v<T, bool>) {
        return v ? "true" : "false";
    } else if constexpr (std::is_enum_v<T>) {
        return std::to_string(static_cast<long long>(v));
    } else if constexpr (std::is_integral_v<T> || std::is_floating_point_v<T>) {
        return std::to_string(v);
    } else {
        return "(?)";
    }
}

inline void report(bool ok, const char* expr, const char* file, int line, const std::string& extra) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("FAIL %s:%d  %s", file, line, expr);
    if (!extra.empty()) std::printf("  [%s]", extra.c_str());
    std::printf("\n");
}

inline int finish(const char* suite) {
    if (g_failures == 0) {
        std::printf("PASS %s (%d checks)\n", suite, g_checks);
        return 0;
    }
    std::printf("FAIL %s (%d/%d checks failed)\n", suite, g_failures, g_checks);
    return 1;
}

// Wrap a suite body so an escaping exception prints its message instead of aborting.
// Usage:
//     int run();
//     int main() { clarity::check::setup(); return clarity::check::guard(run); }
template <typename Fn>
inline int guard(Fn fn) {
    try {
        return fn();
    } catch (const std::exception& e) {
        ++g_failures;
        std::fprintf(stderr, "exception: %s\n", e.what());
        std::printf("FAIL unhandled exception: %s\n", e.what());
        return 2;
    } catch (...) {
        ++g_failures;
        std::printf("FAIL unhandled non-std exception\n");
        return 2;
    }
}

}  // namespace clarity::check

#define CHECK(expr) \
    ::clarity::check::report((expr), #expr, __FILE__, __LINE__, {})

#define CHECK_MSG(expr, msg) \
    ::clarity::check::report((expr), #expr, __FILE__, __LINE__, (msg))

#define CHECK_EQ(a, b)                                                              \
    do {                                                                            \
        const auto& _a = (a);                                                       \
        const auto& _b = (b);                                                       \
        ::clarity::check::report(_a == _b, #a " == " #b, __FILE__, __LINE__,        \
                                 ::clarity::check::to_text(_a) + " vs " +           \
                                 ::clarity::check::to_text(_b));                    \
    } while (0)

#define CHECK_GE(a, b)                                                              \
    do {                                                                            \
        const auto& _a = (a);                                                       \
        const auto& _b = (b);                                                       \
        ::clarity::check::report(_a >= _b, #a " >= " #b, __FILE__, __LINE__,        \
                                 ::clarity::check::to_text(_a) + " vs " +           \
                                 ::clarity::check::to_text(_b));                    \
    } while (0)

#define CHECK_LT(a, b)                                                              \
    do {                                                                            \
        const auto& _a = (a);                                                       \
        const auto& _b = (b);                                                       \
        ::clarity::check::report(_a < _b, #a " < " #b, __FILE__, __LINE__,          \
                                 ::clarity::check::to_text(_a) + " vs " +           \
                                 ::clarity::check::to_text(_b));                    \
    } while (0)

#define CHECK_NEAR(a, b, tol)                                                       \
    do {                                                                            \
        const double _a = static_cast<double>(a);                                   \
        const double _b = static_cast<double>(b);                                   \
        const double _d = _a > _b ? _a - _b : _b - _a;                              \
        ::clarity::check::report(_d <= (tol), #a " ~= " #b, __FILE__, __LINE__,     \
                                 std::to_string(_a) + " vs " + std::to_string(_b)); \
    } while (0)

// guard() lives up in the namespace, above.
