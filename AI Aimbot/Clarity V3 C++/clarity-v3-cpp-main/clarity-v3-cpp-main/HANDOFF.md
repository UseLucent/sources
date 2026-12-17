# HANDOFF

Read this before touching anything. It is written for an agent picking the project up cold —
human or model — and it assumes no memory of the previous session.

Repo: `lnnrlol/clarity-v3-cpp` (private). Owner: `lnnrlol`.
Last handoff written: end of C1, starting C2.

---

## 1. What this is, in one paragraph

A Windows desktop app that watches a square patch of screen, finds characters in it with a small
neural network, and moves the mouse toward one of them to help aim. It is an external tool: it
does not inject into the game, it reads the screen and emits input. It is being ported from a
working Python build to C++, then wired to a licence server and a chat bot so it can be sold.

## 2. The one rule that governs everything

**The Python tree in `oracle/` is the behavioural reference. The C++ must match it, module by
module, verified by automated fixtures.** "This is cleaner" is not an argument; a mismatch is a bug
in the port. If a deviation is genuinely wanted, add an entry to `docs/DECISIONS.md` first.

The oracle is a **pinned git submodule**. `tools/parity.ps1` refuses to run if it is dirty.

## 3. Where the project actually is

| | |
|---|---|
| C0 — scaffold, toolchain, protocol, crypto | **complete**, gate passed |
| C1 — pure-logic port (9 modules) | **complete**, gate passed (ctest 11/11) |
| C2 — platform layer (capture, input) | **not started — this is your job** |
| C3–C8 | untouched; see `PLAN.md` |

Do not skip ahead. C2 is capture and input only; nothing there needs the neural network.

## 4. Your first task, concretely

Port capture, in this order:

1. `client/payload/capture/dxgi.cpp` — Desktop Duplication. Port `Capture` (`oracle/source/main.py:1148-1230`)
   and `CaptureWorker` (`:1233-1284`) faithfully:
   - the region is a centred square of side `fov_size` on the primary display
   - the region is rebuilt only when `fov_size` changes (`update_fov` is compare-and-skip)
   - `capture()` returns `nullopt` rather than throwing when there is no new frame
   - the worker publishes `(seq, frame)` under a condition variable and the consumer waits on a
     new seq; **the worker paces to `capture_fps`**, the consumer never sleeps to pace
2. `client/payload/capture/gdi.cpp` — the fallback, `BitBlt` + `GetDIBits`, selected when DXGI
   fails. Reproduce the oracle's loud warning path (`_console_alert`, `:48-77`) — a silent
   fallback to the slow path is a real user-facing bug.
3. Tests: frame size/layout, region maths under odd `fov_size`, pacing, and that a stalled
   capture makes `wait_frame` time out instead of blocking forever.

Capture has no oracle fixture (it is hardware). Test it against invariants and compare FPS against
the Python build on the same machine — that is the C2 gate.

Then input backends, in this order: SendInput, serial (3 dialects), UDP virtual pad, virtual USB.
Each of those **does** have an oracle fixture shape: record the bytes the Python backend emits for
a fixed call sequence and assert byte equality.

## 5. Rules of the road

- **Commit at the end of every turn**, message prefixed with the phase (`C2: ...`). Push.
- **Update `PROGRESS.md` every turn**: Now / Next / Blocked, tick the phase checklist, and add a
  session-log entry saying what changed and what the next turn is. Not aspirational — true.
- **Run the gate before closing a phase**: `tools/parity.ps1`. Paste the result into the log.
- **A new fixture must actually exercise branches.** During C1 a fixture was generated with every
  event false — the test passed while proving nothing. Check for non-trivial content.
- Never hand-edit a fixture under `tests/parity/fixtures/`. Change `tools/oracle_dump.py` and
  regenerate.
- Never edit `protocol/vectors/` by hand either; `tools/protocol_vectors.py` owns them.
- Write markdown with the editor, **not** PowerShell `Set-Content` — PS 5.1 mangles non-ASCII.
- Cite the oracle line in a comment for every ported block, as the existing ports do.

## 6. Build and test

```powershell
. .\tools\dev-shell.ps1                 # MSVC env; also fixes PATH
cmake --preset default                  # or --preset vs if you cannot dot-source
cmake --build build/default
ctest --test-dir build/default --output-on-failure
.\tools\parity.ps1                      # full gate: fixtures + vectors + build + tests
```

- `cmake` on PATH is **devkitPro's msys2 build** and has no Visual Studio generator. The real one
  is `C:\Program Files\CMake\bin\cmake.exe`; both scripts prepend it themselves.
- Dependencies already fetched: Qt 6.8.3, onnxruntime 1.23.0, DirectML 1.15.4, libsodium, spdlog,
  nlohmann_json. `tools/fetch-deps.ps1` is the only writer of `third_party/`.
- ORT and DirectML versions are pinned to the oracle's Python wheel on purpose. Do not bump them
  without regenerating and re-verifying inference fixtures in C3.

## 7. Things that will bite you

- **Debug abort with no output.** If a test dies, the MSVC debug CRT shows a modal dialog and
  leaves stderr empty — indistinguishable from a hang. `check::setup()` routes CRT reports to
  stderr, unbuffers stdout, suppresses the dialog and names exceptions. Call it first in `main()`
  and wrap the body in `check::guard(run)`. Do not remove it.
- **Windows file locks.** `std::filesystem::remove` fails while an `ifstream` still holds the file.
  Close first, then remove, using the `error_code` overload.
- **`std::span` / `string_view` lifetimes.** A table that returned views into a dead local produced
  garbage names for a whole test run. Prefer owning types in anything static.
- **The oracle uses `wmic`** in `get_hwid`; the C++ uses SMBIOS + CPUID and must keep producing the
  identical hash. `parity_hwid` will catch it.
- **Oracle GUI bug, intentional non-port.** `_on_nav` guards are off by one (PARITY P1). The port
  implements the intended behaviour.

## 8. Files you should read before writing code

| File | Why |
|---|---|
| `PLAN.md` | the plan, the gates, the risk register |
| `PROGRESS.md` | exact current state |
| `docs/DECISIONS.md` | 15 decisions, all binding |
| `docs/PARITY.md` | module status + the fixture format |
| `docs/FEATURES.md` | everything the finished product must do |
| `oracle/source/main.py` | the reference for whatever you are porting |
| `client/core/config.h` | the config surface every module reads |
| `protocol/spec.md` | the client↔server contract (unused until C7, but shapes the loader) |

## 9. What is deliberately not done yet

- No login, no HTTP, no heartbeat (C7). The loader currently fabricates session material.
- No GUI (C5). The menu is Qt6 and comes last.
- No inference wiring (C3).
- No packaging (C6). Tests run from `build/`.
- Curved mouse path (R1) is deferred to C4 by D15.

## 10. Definition of done for C2

Capture rate at least equal to the Python build on the same machine, every input backend emitting
byte-identical payloads to the Python one for a fixed call sequence, no `WH_KEYBOARD_LL` hook
installed anywhere, and `ctest` fully green. Then update `PROGRESS.md`, commit, push.
