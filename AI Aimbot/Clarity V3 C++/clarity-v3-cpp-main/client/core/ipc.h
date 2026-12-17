#pragma once
// The loader <-> payload boundary (docs/DECISIONS.md D6, protocol/spec.md §3).
//
// The payload is mapped into the loader's own process, so there is no separate-process
// IPC: the loader hands the payload a table of function pointers once, at init.
// Everything the payload needs from a live, authenticated session comes through
// LoaderApi::get_session_material - that single dependency is what makes a standalone
// "LoadLibrary and call the export" harness useless.

#include <cstdint>

namespace clarity::ipc {

// Bumped whenever the layout below changes. The payload refuses to run on a mismatch
// instead of reading a shifted struct.
inline constexpr uint32_t ABI_VERSION = 1;

inline constexpr uint32_t MAX_TOKEN_LEN = 4096;
inline constexpr uint32_t SESSION_KEY_LEN = 32;

enum class Status : int32_t {
    Ok = 0,
    Degraded = 1,   // running, but auth/materials are stale - features may misbehave
    Fatal = 2,      // payload cannot continue
};

// Valid until the loader's next heartbeat-received token. The payload must not copy
// the token and assume it stays valid; it re-reads each cycle. Pointers stay alive
// for the lifetime of the session.
struct SessionMaterial {
    const char* token;                 // signed token, NUL-terminated
    const char* session_id;
    const uint8_t* session_key;        // SESSION_KEY_LEN bytes, never null
    uint64_t expires_at_ms;            // server clock, ms
    uint64_t server_time_ms;           // server clock, ms
    const char* entitlements;          // comma separated, may be empty, never null
};

struct LoaderApi {
    uint32_t abi_version;              // == ABI_VERSION
    void* ctx;                         // loader-owned, opaque to the payload

    // Returns null once the session is dead (revoked, superseded, heartbeats failing
    // past tolerance). The payload degrades rather than crashing.
    const SessionMaterial* (*get_session_material)(void* ctx);

    // Payload -> loader logging / health. Never blocks.
    void (*report_status)(void* ctx, Status status, const char* text);

    // Optional: ask the loader to run an extra ad-hoc challenge cycle. May be null.
    bool (*request_refresh)(void* ctx);
};

// Exports. Declared here so the loader can name them without a header ping-pong.
inline constexpr const char* INIT_EXPORT = "clarity_payload_init";
inline constexpr const char* SHUTDOWN_EXPORT = "clarity_payload_shutdown";

enum class InitResult : int32_t {
    Ok = 0,
    AbiMismatch = 1,
    NoSession = 2,
    Unsupported = 3,
};

using PayloadInitFn = int32_t (*)(const LoaderApi* api);
using PayloadShutdownFn = void (*)(void);

}  // namespace clarity::ipc
