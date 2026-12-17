// Sanity: the version parser reads the injected CLARITY_VERSION and nothing else.

#include "check.h"
#include "core/version.h"
#include "core/ipc.h"

int main() {
    using namespace clarity::core;

    const auto v = version();
    CHECK_EQ(version_string(), std::string_view(CLARITY_VERSION));
    CHECK_EQ(static_cast<int>(v.major), CLARITY_VERSION_MAJOR);
    CHECK_EQ(static_cast<int>(v.minor), CLARITY_VERSION_MINOR);
    CHECK_EQ(static_cast<int>(v.patch), CLARITY_VERSION_PATCH);

    CHECK(!build_stamp().empty());

    // the ABI the payload refuses to run against must be the one compiled in
    CHECK_EQ(clarity::ipc::ABI_VERSION, 1u);
    CHECK(clarity::ipc::MAX_TOKEN_LEN >= 512u);

    return clarity::check::finish("version_test");
}
