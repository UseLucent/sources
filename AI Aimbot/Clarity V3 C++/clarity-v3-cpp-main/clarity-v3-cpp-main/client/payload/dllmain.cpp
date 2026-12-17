// Payload - the engine DLL (docs/DECISIONS.md D6).
//
// C0 state: proves the boundary. It validates the ABI, pulls session material through
// the loader's callback table, and reports back. No capture/inference/aim yet.
//
// Deliberately does NOT link Qt or the GPU runtime yet: those arrive as tier-1
// dependencies (docs/DECISIONS.md D7) and must resolve at map time, which is a C7
// concern.

#include "core/ipc.h"
#include "core/version.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace {

const clarity::ipc::LoaderApi* g_api = nullptr;
clarity::ipc::SessionMaterial g_material{};
bool g_have_material = false;

void report(clarity::ipc::Status status, const char* text) {
    if (g_api && g_api->report_status) {
        g_api->report_status(g_api->ctx, status, text);
    }
}

// Mirrors the real engine's per-cycle read: never cache the token, always re-read.
void refresh_material() {
    g_have_material = false;
    if (!g_api || !g_api->get_session_material) return;
    const auto* m = g_api->get_session_material(g_api->ctx);
    if (m == nullptr) return;              // session dead
    g_material = *m;
    g_have_material = true;
}

}  // namespace

extern "C" __declspec(dllexport) int32_t clarity_payload_init(const clarity::ipc::LoaderApi* api) {
    using namespace clarity::ipc;

    if (api == nullptr || api->abi_version != ABI_VERSION) {
        char msg[128];
        std::snprintf(msg, sizeof(msg),
                      "payload abi %u, loader abi %u",
                      ABI_VERSION, api ? api->abi_version : 0u);
        // report_status may be unreachable on a structural mismatch, so also to stdout
        std::printf("[payload] ABI mismatch: %s\n", msg);
        return static_cast<int32_t>(InitResult::AbiMismatch);
    }

    g_api = api;
    report(Status::Ok, "payload init");

    refresh_material();
    if (!g_have_material || g_material.session_key == nullptr) {
        // Worth distinguishing: the payload mapped fine but there is no live session
        // behind it - exactly the case a standalone "LoadLibrary" harness hits.
        report(Status::Degraded, "no session material");
        return static_cast<int32_t>(InitResult::NoSession);
    }

    char msg[160];
    std::snprintf(msg, sizeof(msg), "payload armed, sid=%s exp=%llu ver=%s",
                  g_material.session_id ? g_material.session_id : "?",
                  static_cast<unsigned long long>(g_material.expires_at_ms),
                  clarity::core::version_string().data());
    report(Status::Ok, msg);
    return static_cast<int32_t>(InitResult::Ok);
}

extern "C" __declspec(dllexport) void clarity_payload_shutdown(void) {
    report(clarity::ipc::Status::Ok, "payload shutdown");
    g_api = nullptr;
    g_have_material = false;
}

// Payloads are mapped from memory by the loader, but during development Windows also
// loads this DLL directly - keep DllMain trivial (no work that needs a live loader).
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
