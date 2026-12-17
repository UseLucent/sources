# Clarity C++ — Master Plan of Attack

> Port of the Python `clarity-v3-python` client (Windows desktop app) to C++,
> then unify it with a licence/auth server and a chat-bot front end.
> **This file is stable.** Day-to-day state lives in [`PROGRESS.md`](PROGRESS.md).

| | |
|---|---|
| Repo | `lnnrlol/clarity-v3-cpp` (private) |
| Oracle (behavioural reference) | `lnnrlol/clarity-v3-python`, pinned as `oracle/` submodule |
| Local oracle tree | `..\clarity v3` |
| Target platform | Windows 10/11 x64 only |
| Current phase | **C0 — scaffold + parity harness** |
| Last revised | (see git log on this file) |

---

## 0. How to use this document

1. Read the **decision log** (`docs/DECISIONS.md`) before proposing changes to locked choices.
2. Find the current phase in [`PROGRESS.md`](PROGRESS.md). Work only inside it.
3. Every phase has a **Gate**: a command that must pass before the phase closes. Never mark a
   phase done on intent — run the gate.
4. `PLAN.md` changes only at a phase gate, and always gets a dated line in the revision log
   at the bottom of this file.
5. Anything not written down here is not agreed. Add it, then build it.

**Hard rule:** the Python tree is the *oracle*. When the two disagree, the Python wins until a
decision log entry says otherwise. "It makes more sense this way" is not a parity argument.

---

## 1. What the software is

A Windows desktop application that:

1. **Watches a square region at the centre of the screen** (typically 240–480 px) many times a
   second, directly from the GPU compositor.
2. **Finds people in that region** with a small ONNX neural network (one model per game),
   running on the GPU.
3. **Smooths the aim** — moves the real cursor / a virtual device toward the chosen detection
   according to a tunable curve, pickiness radius, and smoothing filter.
4. **Optionally draws** boxes, circles, crosshair and lines on top of the game, and shows a live
   view of what the network sees.
5. **Can send clicks** when the crosshair is already on a target.
6. Offers several ways to deliver mouse/controller input (built-in API, virtual controller,
   external microcontroller over a serial port, virtual USB mouse).

It runs entirely outside the game process — it never injects into the game, it just looks at the
screen and moves the mouse.

**Non-goals of the port:** new features, retuned defaults, "improved" maths. Port first, tune later.

---

## 2. Locked decisions

Full rationale in `docs/DECISIONS.md`. Summary:

| # | Decision | Rationale (short) |
|---|---|---|
| D1 | **Strict parity.** Python is the oracle, module by module, fixture by fixture. | Removes "it feels different" regressions; a rewrite has no safety net. |
| D2 | **Client is C++; server + bot are Go.** | Server holds the signing key and the app secret. Go gives memory-safe HTTP parsing, stdlib crypto, single static binary. Contract is bound by golden vectors, not by shared source. |
| D3 | **No OpenCV.** | Used in 4 places, all replaceable in ~100 lines total. Dropping it removes the Media Foundation dependency, the `mf_stubs` hack and a whole class of "DLL load failed" crashes. |
| D4 | **WinHTTP, not libcurl.** | Zero shipped dependencies, native Schannel TLS, certificate pinning via SPKI hash. |
| D5 | **MSVC only** (VS 2022/2026), CMake + Ninja, vcpkg manifest mode. | Both the prebuilt GPU runtime and prebuilt Qt are MSVC; MinGW would mean rebuilding half the stack. |
| D6 | **Payload/loader split from day one** (spec §7). | The boundary is the hard part; retrofitting it later costs more than building it now. |
| D7 | **Big dependencies are Tier 1**: downloaded once, cached, hash-verified, never shipped in the loader. | 375 MB dist today → ~600 KB loader + one-time cache + ~2 MB per-launch payload. |
| D8 | **Tier 1 cache lives in `%LOCALAPPDATA%`**, not next to the exe. | The Panic feature deletes the exe's folder; a 176 MB re-download per panic is unacceptable. |
| D9 | **Loader UI is native Win32 + Direct2D** (~600 KB). Qt6 is a Tier 1 dependency used by the payload only. | Keeps the loader genuinely small and dependency-free; the login screen is 3 elements. |
| D10 | **Same config schema and file paths as the Python build.** | A user can drop the C++ build over an existing install and A/B them. |
| D11 | **Commit + push every work turn.** | Durable history, cheap rollback, reviewable diffs. |

---

## 3. Architecture

```
                    ┌──────────────── one-time, cached, hash-verified ────────────────┐
                    │ Tier 1 deps in %LOCALAPPDATA%\Clarity\deps\<ver>\               │
                    │   onnxruntime + DirectML runtime   (~63 MB)                     │
                    │   Qt6 runtime (menu + overlay)      (~32 MB)                    │
                    │   virtual device helper DLL          (~4 MB)                    │
                    │   encrypted ONNX models            (8–36 MB, per model)         │
                    └────────────────────────────────────────────────────────────────┘
                                          ▲
                                          │ fetch on first run / when missing
┌─────────────┐   OAuth + heartbeat   ┌───┴──────────────┐   serves encrypted   ┌──────────┐
│  Clarity    │◄─────────────────────►│  authd (Go)      │◄───── payload ──────│ payload  │
│  loader exe │   signed session tok  │  sqlite + ed25519│                     │  .dll    │
│  (~600 KB)  │                       └────────┬─────────┘                     └──────────┘
│  login UI   │                                │ events / redeem
│  PE loader  │                       ┌────────┴─────────┐
│  heartbeat  │                       │  bot (Go, DPP)   │
└──────┬──────┘                       │  /redeem, roles  │
       │  in-process function ptrs    └──────────────────┘
       └──────────────────────────────► payload dll (decrypted in memory, never on disk)
                                        capture · detect · aim · input · overlay · menu
```

**Why the split is real (not cosmetic):** the payload receives a callback table from the loader at
load time. Without a live, authenticated loader feeding it session-derived material, the payload
cannot function. A 20-line "loader" that just calls `LoadLibrary` on the payload gets nothing.

### 3.1 Trust boundary

Everything security-relevant is decided **server-side**: is this account licensed, is it banned,
how many machines, is this session still alive. The client holds no boolean "logged in" flag — it
holds a rotating session key, and sensitive work is keyed off it. Reaching the server is mandatory
(no offline mode). See `protocol/spec.md` for the exact wire format.

---

## 4. Repository layout

```
clarity-v3-cpp/
  PLAN.md   PROGRESS.md   CHECK.md
  docs/      DECISIONS.md  PARITY.md  FEATURES.md
  protocol/  spec.md  vectors/            <- the contract; server and client both assert it
  oracle/    (submodule -> clarity-v3-python, pinned commit)
  assets/
    models/                               <- encrypted ONNX, copied from the oracle
    fonts/                                <- Poppins (UI)
  client/
    loader/    main.cpp, auth, heartbeat, http(WinHTTP), pe_loader, ui_native
    payload/   dllmain, ipc contract, engine/{capture,inference,postprocess,track,aim,trigger},
               input/{sendinput,serial,udp_vpad,usb_hid}, overlay
    gui/       Qt6: menu, pages, widgets, esp overlay, viewer, presets
    core/      config, hwid, crypto, keycodes, colours, logging  (shared by loader+payload)
  server/
    authd/     Go: oauth, sessions, licenses, devices, payload serving, admin
    bot/       Go: slash commands, role sync, grace windows
  tools/       dev-shell.ps1  parity.ps1  oracle_dump.py  sync-oracle.ps1  fetch-deps.ps1
  tests/       parity/ (golden fixtures)  unit/  integration/
  third_party/ vendored single-file deps (PE loader, json), pins
```

---

## 5. Toolchain & prerequisites

Installed and verified: Python 3.10, VS 2022 + 2026, CMake 4.0, Ninja 1.13, git 2.49, Go 1.26, `gh`.

To bootstrap in C0:

| Item | How | Pin |
|---|---|---|
| vcpkg | submodule in `third_party/` + `bootstrap-vcpkg.bat` | commit hash |
| Qt6 | `aqtinstall` into `third_party/Qt` | exact 6.8.x version |
| onnxruntime + DirectML | official prebuilt zip, fetched by CMake | version + SHA256 |
| libsodium, nlohmann/json, spdlog | vcpkg manifest | versions file committed |

`tools/dev-shell.ps1` enters the MSVC environment (`vcvars64`) so `cl`/`ninja` work from any shell.

---

## 6. Phase plan

Legend: **Gate** = the command that proves the phase is done. No gate pass, no phase close.

### C0 — Scaffold and parity harness *(current)*
- [ ] Repo, `.gitignore`, docs set, protocol spec + first vectors
- [ ] Toolchain bootstrap (vcpkg, Qt, pinned GPU runtime, vendored deps)
- [ ] Oracle submodule + `oracle_dump.py` + fixture format + C++ fixture reader
- [ ] First two green fixtures: aim-response maths, config round-trip
- **Gate:** `tools/parity.ps1` builds and runs; both fixtures pass; `cmake --build` clean.

### C1 — Pure-logic port
Config (same schema/paths), HWID, model decryption, keycode tables, colour parsing, target
selection, aim response, click-when-on-target, box-suppression maths. The curved mouse path (R1) is
deferred to C4 - see D15.
- **Gate:** every module in `docs/PARITY.md` has a fixture, and `parity.ps1` is green.

### C2 — Platform layer
GPU-compositor capture (with a GDI fallback), all input backends, hotkey sampling, timers,
logging. Nothing here touches the network or the neural network.
- **Gate:** capture rate ≥ Python's on the same machine; each input backend emits byte-identical
  payloads to a loopback capture; hotkeys verified without installing a keyboard hook.

### C3 — Inference
Runtime integration, GPU adapter selection, preprocessing. **Measure our model's cost against the
reference's 6 M-parameter model before attributing any gap to the execution provider (R5).**
- **Gate:** preprocessed tensor matches the oracle within tolerance on 20 fixture frames;
  detection rate ≥ Python's.

### C4 — Runtime loop
Capture thread, pipeline wiring, target lock, aim output, click logic, overlay data channel,
capture-exclusion flag, controller passthrough.
- **Gate:** side-by-side in-game run against Python; same lock behaviour and same cursor output.

### C5 — Qt6 interface
Full menu port (6 pages, all card/row widget types), on-screen overlay, live viewer, presets,
panic wipe, login window hand-off.
- **Gate:** `--screenshot` output visually matches the Python screenshot for all 6 pages.

### C6 — Packaging
Loader dist, Tier 1 manifest + downloader with resume + hash verification, installer replacing
the `.bat` chain, build stamps.
- **Gate:** clean VM install → first run → deps fetched once → second run fetches nothing.

### C7 — Auth integration
Wire loader to real server, payload serving, session-keyed decryption, standalone-harness test.
- **Gate:** the "20-line loader" harness fails to use the payload; revoking a session kills a
  live client within one interval.

### C8 — Hardening
Pinning, integrity checks, obfuscation/packing of the sensitive routines, anti-dump measures.
- **Gate:** debugging and memory-dumping are measurably harder than the unprotected build.

### Parallel track S — server + bot *(independent of C1–C6)*
S1 schema + key issue/verify core · S2 OAuth + session flow + vectors · S3 bot commands and
role/grace sync · S4 payload serving · S5 ops (version gating, alerting, rotation plan).
Server work may start any time after C0 freezes `protocol/`; it never blocks the client.

---

## 7. Parity harness

The mechanism that makes D1 real:

1. `tools/oracle_dump.py` runs in the Python tree and writes fixtures: deterministic inputs →
   recorded outputs (float arrays, decision lists, config round-trips), stored under
   `tests/parity/fixtures/` as a tiny self-describing binary + JSON header.
2. `client/core/` and later modules read those fixtures in a normal C++ unit test and assert
   equality (exact for integers/decisions, tolerance for float chains).
3. `tools/parity.ps1` rebuilds the fixtures from the pinned oracle commit and runs the tests.
   Fixtures are **regenerated, not hand-edited** — if they change, the oracle changed.
4. `docs/PARITY.md` tracks, per source module: python file:lines → C++ file → fixture → status.

Tolerance policy: aim maths `1e-4`, preprocessing `2/255`, decision lists exact.

---

## 8. Risk register

| Risk | Impact | Mitigation |
|---|---|---|
| GUI is the long pole (~3k lines of custom-painted widgets) | Schedule | It is C5, last; everything before it is independently useful. |
| Parity drift on the odd code path that only runs when capture size ≠ model input | Wrong aim scaling | Explicit fixtures for the letterbox path; it is small. |
| Exclusive-fullscreen games capture blank | Broken core feature | Keep the GDI fallback path from Python; verify on 3 games in C2 gate. |
| Qt6 / GPU runtime version drift | Build breaks months later | Both pinned by version + hash; `fetch-deps.ps1` is the only writer. |
| C++ memory-safety slips in crypto compares | Silent auth weakening | libsodium for all compares; a checklist item in `CHECK.md`; review pass at C7. |
| Payload cannot resolve Qt from the Tier 1 cache at load | Payload won't load | Resolution order tested in C7 gate; loader adds the cache dir to the search path before mapping. |
| Antivirus flags a fresh unsigned exe | User friction | Sign at C6 if cheap; document exclusion otherwise. |
| Submodule drift between the two repos | Fixtures unreproducible | Fixtures pinned to a submodule commit; `parity.ps1` refuses to run dirty. |

---

## 9. Progress protocol

- `PROGRESS.md` is the **only** file written every turn: current phase, Now / Next / Blocked,
  session log, and the checkbox mirror of the current phase.
- A phase closes only when its **Gate** command passes and the output is pasted into the log.
- Each turn ends with `git commit` + push. Message = `C<phase>: <what changed>`.
- `CHECK.md` is run between turns by an external reviewer model; its findings become `Blocked`
  entries or fixes before new work starts.
- `PLAN.md` edits are deliberate, dated, and listed in the revision log below.

---

## 10. Revision log

| Date | Change |
|---|---|
| C0 | Initial plan: scope, 11 locked decisions, phase plan C0–C8 + server track, parity harness, risks. |
| C0 | Added `docs/REFERENCE_NOTES.md` (assessment of a well-regarded peer implementation). D13 (references are read, not vendored — licence), D14 (DirectML now, CUDA optional later). R1/R3 folded into C1, R5 into C3, R4 into C8. |
