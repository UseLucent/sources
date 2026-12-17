// Loader - the small entry point (docs/DECISIONS.md D6, D9).
//
// C0 state: dev console build. Prints version, fabricates session material, loads the
// payload next to the exe and drives the init contract. No login, no HTTP, no GUI yet.
//
// The fabricated material here stands in for what the OAuth + heartbeat layer will
// supply at C7; keeping the shape identical means the payload never changes when the
// real source is wired in.

#include "core/ipc.h"
#include "core/version.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace {

// --- dev console (the shipped loader is a GUI subsystem exe) -----------------
constexpr DWORD kAttachParentProcess = 0xFFFFFFFFu;

void ensure_console() {
    if (AttachConsole(kAttachParentProcess)) return;
    if (!AllocConsole()) return;
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
    SetConsoleTitleW(L"Clarity V3 - dev console");
}

// --- fabricated session (replace at C7) --------------------------------------
clarity::ipc::SessionMaterial g_material{};
std::string g_token;
std::string g_sid;
std::string g_ent;

uint8_t g_key[clarity::ipc::SESSION_KEY_LEN] = {0x42};

const clarity::ipc::SessionMaterial* get_session_material(void*) {
    return &g_material;
}

void report_status(void*, clarity::ipc::Status status, const char* text) {
    const char* tag = status == clarity::ipc::Status::Ok        ? "ok"
                      : status == clarity::ipc::Status::Degraded ? "degraded"
                                                                 : "fatal";
    std::printf("[loader] payload -> %s: %s\n", tag, text ? text : "");
}

bool request_refresh(void*) { return true; }

void seed_dev_material() {
    g_token = "dev.token";
    g_sid = "dev-session";
    g_ent = "pro";
    g_material.token = g_token.c_str();
    g_material.session_id = g_sid.c_str();
    g_material.session_key = g_key;
    g_material.entitlements = g_ent.c_str();
    g_material.expires_at_ms = GetTickCount64() + 60'000;
    g_material.server_time_ms = GetTickCount64();
}

std::wstring sibling_path(const wchar_t* name) {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    const auto slash = p.find_last_of(L"\\/");
    p.resize(slash == std::wstring::npos ? 0 : slash + 1);
    return p + name;
}

}  // namespace

// GUI subsystem exe (the shipped loader has no console window), so the entry point is
// wWinMain - ensure_console() attaches or allocates one for the dev build.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    ensure_console();

    std::printf("Clarity V3 loader %s (build %s)\n",
                clarity::core::version_string().data(),
                clarity::core::build_stamp().data());
    std::printf("ipc abi v%u\n", clarity::ipc::ABI_VERSION);

    seed_dev_material();
    clarity::ipc::LoaderApi api{
        .abi_version = clarity::ipc::ABI_VERSION,
        .ctx = nullptr,
        .get_session_material = &get_session_material,
        .report_status = &report_status,
        .request_refresh = &request_refresh,
    };

    const std::wstring dll = sibling_path(L"payload.dll");
    HMODULE mod = LoadLibraryW(dll.c_str());
    if (mod == nullptr) {
        std::printf("[loader] payload.dll not found next to the exe (err %lu)\n", GetLastError());
        return 1;
    }

    auto init = reinterpret_cast<clarity::ipc::PayloadInitFn>(
        GetProcAddress(mod, clarity::ipc::INIT_EXPORT));
    auto shutdown = reinterpret_cast<clarity::ipc::PayloadShutdownFn>(
        GetProcAddress(mod, clarity::ipc::SHUTDOWN_EXPORT));
    if (init == nullptr) {
        std::printf("[loader] export '%s' missing\n", clarity::ipc::INIT_EXPORT);
        return 1;
    }

    const auto rc = init(&api);
    std::printf("[loader] payload init -> %d%s\n", static_cast<int>(rc),
                rc == static_cast<int>(clarity::ipc::InitResult::Ok) ? " (armed)" : "");

    if (shutdown) shutdown();
    FreeLibrary(mod);

    std::printf("[loader] done.\n");
    return rc == static_cast<int>(clarity::ipc::InitResult::Ok) ? 0 : 1;
}
