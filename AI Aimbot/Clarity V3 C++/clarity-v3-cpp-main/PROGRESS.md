# PROGRESS

> Living status file. **Updated every work turn.** Nothing here is aspirational — only what is
> actually true right now. See `PLAN.md` for the stable plan and phase gates, `HANDOFF.md` before
> taking over.

| | |
|---|---|
| Current phase | **C3 — COMPLETE** |
| Phase gate | C2 gate: capture rate ≥ python, byte-identical backend payloads, no keyboard hook |
| Last turn | C2 turn 7: hotkeys, timing, BGRA frame layout, gate |
| Next turn starts with | C4 runtime loop |

---

## Now

- C2 input backends. SendInput and the three serial dialects are ported and byte-verified.

## Next

1. UDP virtual pad (`payload/input/udp_vpad.cpp`) + its datagram fixture.
2. Virtual USB backend via `LoaderApi` (E8) + ABI/pump fixtures.
3. Hotkey sampling wiring + timers/logging to close C2.
4. Then the C2 gate: capture rate vs python, byte-identical payloads, no keyboard hook.

## Blocked

| Item | Blocked by | Since |
|---|---|---|
| Live inference wiring | needs C3 (ORT integration); capture is testable without it | — |

## Open questions

| Question | Needed by | Answer |
|---|---|---|
| Second GPU present to test adapter picking? | C3 gate | no second GPU; a second machine may be used for the smoke test |
| Signing certificate for the exe (or ship unsigned)? | C6 | — |
| Curved mouse path (R1) | C4 | deferred by D15 |

---

## Phase checklist (mirror of PLAN.md section 6 — tick as completed)

### C0 — scaffold + parity harness ✅ COMPLETE
- [x] Repo created, `.gitignore`, docs set
- [x] `protocol/spec.md` frozen for v1 + vectors generated and asserted
- [x] Toolchain bootstrap (vcpkg, pinned Qt 6.8.3, pinned ORT 1.23.0 + DirectML 1.15.4)
- [x] Oracle submodule + `oracle_dump.py` + fixture format + C++ fixture reader
- [x] First two green fixtures (aim response 256/256, config dumps)
- [x] **Gate:** `tools/parity.ps1` green, `cmake --build` clean
- [x] Extra: crypto port (libsodium wrappers) asserted against protocol vectors — 48 checks
- [x] Extra: loader↔payload boundary verified at runtime

### C1 — pure-logic port ✅ COMPLETE
- [x] config (same schema/paths) — 255 checks vs the oracle, incl. coercion + round-trip
- [x] hwid — 64-hex fingerprint reproduced exactly (native SMBIOS + CPUID replace wmic)
- [x] model decryption — AES-CBC round trip, bad padding rejected
- [x] key code tables — full oracle table, normalisation and mouse-name set
- [x] colour parsing — incl. python `int(x,16)` edge cases
- [x] target selection — stickiness, switch ratio, grace window (2 configs)
- [x] aim response
- [x] click-when-on-target — settle delay, single-fire, auto pump, disarm
- [x] box suppression — NMS incl. ties/boundary/degenerate, both layouts
- [x] **Gate:** every module in `docs/PARITY.md` has a passing fixture — ctest 11/11

### C2 — platform layer *(current)*
- [x] GPU-compositor capture (live: DXGI 132 fps at 240×240)
- [x] GDI capture fallback + `_console_alert` (live: GDI 98 fps at 128×128)
- [x] input: normal Windows mouse API — whole-`INPUT` byte parity, buffer-reuse quirk kept
- [x] input: serial microcontroller — 3 dialects, bytes + logs pinned (no-zero-guard quirk kept)
- [x] input: virtual controller over UDP — datagrams, clamp and sens floor pinned
- [x] input: virtual USB device - init retry, emit clamps, teardown order, identity
- [x] input: RP2040/RP2350 raw HID - usage-page discovery, report bytes, 1 s reconnect throttle (D16)
- [x] hotkey sampling - `core/edge.h` latch; `GetAsyncKeyState` only, no hook
- [x] timers - `core/timing` (steady clock, ceil-ms sleep, timer-period RAII)
- [ ] **Gate:** capture rate ≥ Python; byte-identical backend payloads; no keyboard hook

### C3 — inference
- [x] runtime integration (ORT C++ + DML EP, pinned 1.23.0)
- [ ] GPU adapter pick
- [x] preprocessing (BGRA stride, exact fast path, letterbox; 20-frame fixture)
- [x] **Gate:** tensor parity on 20 frames (12 exact); pipeline rate 608 vs python 589 (median of 4)

### C4 — runtime loop
- [x] capture thread (worker wiring, oracle order)
- [x] pipeline wiring (capture -> infer -> suppress -> lock -> aim -> input)
- [x] target lock (tracker) + aim gate + stick recentre
- [x] aim output (deadzone path; `aim_path=curve` behind D18)
- [x] click logic (crosshair-in-box + settle)
- [x] overlay data channel (`channels.h`) + annotated preview publishing
- [x] capture exclusion flag (`core/streamproof`)
- [x] controller passthrough gate (listener thread itself lands with the GUI in C5)
- [x] curved mouse path (R1, opt-in, seeded, deterministic)
- [ ] **Gate:** side-by-side in-game run

### C5 — Qt6 interface
- [ ] widget set (shell + theme tokens done)
- [ ] 6 pages
- [ ] overlay
- [ ] live viewer
- [ ] presets
- [ ] panic wipe
- [ ] **Gate:** screenshot match, all pages

### C6 — packaging
- [ ] loader dist
- [ ] dependency manifest + downloader (resume, hash verify)
- [ ] installer
- [ ] **Gate:** clean-VM install; second run fetches nothing

### C7 — auth integration
- [ ] login wiring
- [ ] heartbeat
- [ ] payload serving + keying
- [ ] standalone-harness negative test
- [ ] **Gate:** harness fails without a loader; revoke kills a live client

### C8 — hardening
- [ ] pinning
- [ ] integrity checks
- [ ] packing of sensitive routines
- [ ] anti-dump measures
- [ ] **Gate:** debugging/dumping measurably harder

---

## Session log

*(newest first — one entry per turn: what changed, gate output if run, what the next turn is)*

### C5 · turn 1 — theme and window shell
- `gui/theme.{h,cpp}`: the PROMPT.md token table (colours, metrics, radii) and the nav icon set
  as inline SVG, tinted per state.
- `gui/main.cpp`: frameless translucent panel, acrylic composition, sidebar with exclusive
  self-painted nav pills, drag strip, close button, stacked pages with placeholders.
- `--screenshot <path>` and `--selftest` exist from the first commit. Selftest renders and
  asserts painted pixels (panel opaque and dark, margins transparent, active pill is the
  accent, inactive is not, glyphs in the top bar) because the model cannot look at images; the
  C5 gate extends this into a diff against oracle screenshots.
- Wiring notes: Qt comes from the pinned aqtinstall tree; the DLLs *and* the platform plugins
  are staged next to the binary (a bare exe copy exited STATUS_DLL_NOT_FOUND).
- Bug in my own harness: the screenshot path used argv[i] (the flag) instead of argv[i+1], so it
  wrote a file literally named `--screenshot`.
- Gate: ctest 27/27, gui_selftest included.
- Next: widget set (toggle, slider, combo, key capture, colour popup), then page contents.

### C4 · turn 3 — review pass on the last four commits
- Five defects, the first two serious.
1. **`start()` after `stop()` without `join()` terminated the process** - assigning to a
   joinable `std::thread` calls terminate. It now reaps the previous thread first.
2. **`ConfigManager` had no mutex at all** (the oracle has one), and `get()` hands out the live
   object, so the GUI and the loop could tear a `Config` - including mid-`std::string`.
   Added the lock, `apply_locked` for the already-locked caller, and `snapshot()`; the loop now
   reads one consistent copy per frame instead of the live object.
   First attempt deadlocked: `reload()` locked and then called the locking `apply()`; MSVC
   reports it as EDEADLK, which the reloader recorded as a load failure.
3. overlay publish copied the detection vector; now moves it.
4. `draw_rect`/`draw_line`/`draw_circle` presented their full extent even when off-frame, so a
   wild box stepped millions of clipped pixels. Bounds are clamped / rejected up front.
5. the round-trip test called `std::stoi` on a possibly-partial string and let it escape a
   worker thread (terminate, not a failure). Guarded.
- Regressions added: start/stop/start without join, and a 2000-read concurrent `snapshot()`
  against a writer doing `apply`+`reload`, asserting the two fields always agree.
- Gate: ctest 26/26 both toolchains; config parity now runs 2235 checks.

### C4 · turn 2 — preview annotation, streamproof, live run
- `payload/render/annotate`: E19 port without OpenCV - box/line/circle/disc primitives with
  clipping, a built-in 5x7 digit font standing in for cv2.putText, corner and outline styles,
  target marker. Wired into the preview publish so the viewer gets an annotated feed.
- `core/streamproof`: `SetWindowDisplayAffinity` wrapper (WDA_EXCLUDEFROMCAPTURE), fail-soft
  like the oracle.
- Live run, real capture + real DirectML inference + fake input: **47 overlay frames in 3 s**,
  model loaded on the 5070, loop starts and stops cleanly. Stands in for the in-game pass.
- Gate: ctest 26/26 in Debug/MSVC and RelWithDebInfo/MinGW.
- Remaining C4 work is the in-game A/B itself, which needs the GUI (C5) to be usable.

### C4 · turn 1 — runtime loop
- `payload/runtime/runtime.{h,cpp}`: port of `RuntimeThread._run_impl` in oracle order -
  capture wait -> inference -> layout dispatch -> space scaling -> own-player filter -> tracker
  -> assist gate (incl. the DS4-passthrough trigger gate) -> FOV gate -> aim -> move -> click
  -> overlay publish -> throttled preview -> rate-limited errors -> 3 s status.
- Everything platform-shaped is behind `Options` (capture/inference/input factories, hotkey,
  ADS, log) and `inline_capture` pulls frames synchronously, so `tick()` is drivable frame by
  frame with no GPU, desktop or device. `prepare()` initialises without starting the thread.
- `payload/runtime/channels.h`: mutex-guarded last-value overlay/preview handoff, single
  writer. `payload/aim/curve`: seeded Box-Muller jitter plus a lateral bow that fades to
  straight as the crosshair closes; opt-in via `aim_path=curve` (D18).
- 34 checks: curve determinism/divergence, in-range move, out-of-FOV silence, aim disabled,
  hotkey released, ADS FOV selection, own-player filter (dropped and kept under ADS), trigger
  fires after settle, empty-frame overlay.
- Two bugs the tests caught: the native `[1,N,6]` branch used `cols()` as the row count
  (read 36 floats from a 6-float output), and `FakeInference` could not default-construct
  because the base had no default ctor and `Impl` is incomplete in the header.
- Gate: ctest 24/24.
- Next: review pass (CHECK.md), then streamproof helper and controller passthrough.

### C3 · turn 2 — rate gate
- Benchmarked the pipeline (capture excluded: it is refresh-bound at ~60 Hz and masked
  everything). Pooled 24 captured frames, looped prepare+infer+postprocess for 3 s in both
  builds. **C++ median 608 fps vs Python 589** — gate met.
- Getting there needed two honest fixes: preprocess became a single pass over the pixels
  (one row read, three plane writes) instead of three strided passes, and the raw-yolo
  suppression became a template so an onnxruntime `float` buffer is no longer widened to
  `double` every frame.
- **Real bug found on the way:** my call sites passed `cols()` as channels and `rows()` as
  anchors. `rows()` is the channel dim for `[1, 4+nc, anchors]`; with the swap the decoder read
  a transposed matrix and invented detections that the oracle did not produce (2/frame on a
  blank desktop vs 0). Settled it with a synthetic tensor where the correct answer is known:
  channel-major yields the right box, anchor-major yields none.
- MinGW could not compile the ORT/DirectML headers: `_stdcall` is undefined (defined it),
  DirectML.h needs SAL annotations (included `sal.h`), and `onnxruntime_c_api.h` redefines
  `_In_reads_opt_` *without parameters*, so DirectML.h has to be parsed before the ORT headers.
- Gate: ctest 23/23 in Debug/MSVC and RelWithDebInfo/MinGW.
- Next: C4 runtime loop.

### C3 · turn 1 — session, provider chain, preprocess
- `payload/inference/preprocess`: BGRA/stride in, planar RGB /255 out. Fast path exact;
  letterbox path reimplements cv2's resize+pad. 20-frame fixture, 12 of them fast-path and
  asserted **exactly** (0 tolerance), letterbox at 2/255.
- `payload/inference/session`: decrypt, ORT session via DML on the best-VRAM adapter then
  other ordinals then CPU, warmup, shape read, raw output copy. CPU fallback raises the same
  loud warning as the oracle.
- Live smoke test: DML session on the RTX 5070, 320×320 input, **1 ms/run**, output
  `[1,5,2100]` correctly classified as raw-YOLO. SKIPs cleanly without a GPU.
- Two bugs found: the letterbox mapping used the single letterbox scale instead of the two
  per-axis ratios the oracle's rounded resize produces (off by up to 0.5 on every letterboxed
  pixel), and ORT 1.23 requires output names on `Run()`.
- Model key stays hardcoded per **D17**; note added that it moves server-side at C7.
- Gate: ctest 22/22.
- Next: detection-rate comparison against the Python build, then close C3.

### C2 · turn 8 — RP2040/RP2350 raw HID
- Ported the V2.2 integration (`Clarity Makcu V2.2/source/pro/main.py:1462-1533`): discovery by
  vendor usage page `0xFF00` / usage `0x01`, report id `0x02`, 64-byte payload
  `[0x01][dx][dy][wheel][buttons]`, dx/dy/wheel clamped to ±127, click as a down/up pair.
- `payload/input/factory` added (oracle `create_input_backend`); `rp2040` now resolves to raw
  HID and unknown names still fall back to SendInput. 2350 spellings fold onto the id.
- Everything is fail-soft: a write failure drops the handle, reopening is throttled to 1 s, and
  nothing throws into the aim loop. 96 checks cover report bytes, clamping, throttle timing
  (including that a retry inside the window does nothing), the failure path, and the factory map.
- Deliberate deviation from the oracle, recorded as **D16**: the oracle's RP2040 path is serial.
  The serial class is kept for old firmware; `rp2040_port` stays in the schema but is unused.
- Gate: ctest 19/19 in Debug/MSVC and RelWithDebInfo/MinGW.
- Next: C3 inference.

### C2 · turn 7 — hotkeys, timing, gate
- `core/edge.h` rising-edge latch (one fire per press, re-arms on release) and
  `core/timing` (steady clock, ceil-ms sleep, `timeBeginPeriod` RAII). Hotkeys stay
  `GetAsyncKeyState`-only, so still no `WH_KEYBOARD_LL` anywhere.
- Frame layout changed to **BGRA + explicit stride**: the oracle slices `[:, :, :3]`, a numpy
  *view*, so the de-alpha step belongs in preprocess, not capture. Removed a whole-frame
  copy; mss went 216 → 236 fps as a result.
- Release preset now builds under g++ as well as MSVC. That surfaced three real portability
  bugs: missing `<cstring>`, a nested-struct default argument GCC rejects, and MSVC-only
  `#pragma comment(lib)` (moved to CMake; `-municode` added for the loader).
- **Gate results** (same machine, same regions, 1 s each):
  | | Python | C++ release |
  |---|---|---|
  | GDI / mss, 128×128 | 236.3 fps | **238.4 fps** |
  | DXGI / bettercam, 240×240 | 219.9 fps | 200–202 fps |
  Byte-identical input payloads: **yes**, all four backends. Keyboard hook: **none**.
- **Exception:** DXGI is ~9 % below the oracle. Timeout tuning (0/1/2/4 ms) does not move
  it; the residual is per-frame COM/refcount overhead versus a mature third-party wrapper.
  It is above the 144 fps runtime target and the fallback reaches parity, so C2 closes with
  the gap recorded rather than hidden. Revisit if C3 profiling shows capture-bound frames.
- Gate: ctest 18/18 in **both** Debug/MSVC and RelWithDebInfo/MinGW.
- Next: C3 inference.

### C2 · turn 6 — virtual USB backend
- `payload/input/usb_hid.{h,cpp}`: the ClarityAim port. ABIs pinned with `static_assert`
  (DX at offset 2, state size 10) because the Go/CGO struct is naturally aligned.
- Fixtures: init sequence with a fake DLL (the first `NewUSBServer` fails, forcing the
  3241→3243 retry), emit clamping (int16 range, button byte mask), teardown order
  (device → bus → server), and the machine-derived VID/PID.
- The VID/PID generator reproduces CPython's MT19937 seeding and `choice`/`randint` exactly.
  **Two bugs found by pinning it**, both mine: the seeding used `nbits/32 + 1` instead of
  `ceil(nbits/32)`, which inserted a spurious zero key word on exact multiples of 32 and
  shifted every draw; and the probe initially proved nothing because nodes above 32 bits
  happened to agree. With the spare word removed, all five probe seeds match and the raw
  state is now asserted directly, not just the final pick.
- Port-only seams added deliberately: `Options::{load_api, sleep, node, dll_path,
  start_threads}` so the fixture is deterministic without a driver or hc.dll.
- Gate: build clean, ctest 17/17.
- Next: hotkey wiring + timers/logging, then the C2 gate.

### C2 · turn 5 — UDP virtual pad
- `payload/input/udp_vpad.{h,cpp}`: port of the DS4/reWASD backend, socket behind a seam.
- Fixture sweeps three sensitivities, including one below the 0.05 floor, and pins:
  four-decimal wire format, the [-1, 1] clamp, live sensitivity read, no zero-delta guard,
  a single zero packet on reset followed by close, and silence afterwards.
- Send failure is logged without closing the socket (a transient UDP error must not
  permanently disable the backend).
- Test bug: the fixture's `sent` array appends the reset packet last, so comparing the whole
  array before `reset()` over-counted by one. Fixed in the test, not the fixture.
- Gate: build clean, ctest 16/16.
- Next: virtual USB backend (the largest, E8).

### C2 · turn 4 — serial backends
- `payload/input/serial.{h,cpp}`: base + Makcu / Arduino / RP2040, port behind a seam.
- Fixture pins, deliberately: no zero-delta guard (move(0,0) writes), only Makcu clicks and
  it ignores the button, write failures log and do not propagate, a port that will not open
  leaves the backend unavailable (the runtime then falls back).
- Test bug worth remembering: the backend destroys the port on reset(), so observing it via a
  raw pointer dangles. Observations now live in a struct owned by the test.
- Gate: build clean, ctest 15/15.
- Next: UDP virtual pad.

### C2 · turn 3 — SendInput backend
- `client/payload/input/backend.h` (ABC, oracle :325-341) and `sendinput.{h,cpp}` (:371-401).
- `tools/oracle_dump.py::dump_sendinput` swaps `user32!SendInput` for a recorder and captures
  the **whole 40-byte INPUT struct** per call, so the fixture pins bytes, not intentions.
- `tests/parity/sendinput_parity.cpp` replays the sequence and compares every blob. It also
  asserts the quirks directly so a future "cleanup" cannot quietly undo them:
  - `move(0,0)` sends nothing;
  - unknown button names send nothing;
  - **a click carries the previous move's dx/dy** (the buffer is reused and click only
    rewrites dwFlags) — verified at byte offsets 8 and 12;
  - `reset()` emits nothing and `is_available()` is unconditional.
- Struct size and all six flag constants are asserted against the oracle's.
- Gate: build clean, ctest 14/14.
- Next: serial backend (three wire dialects).

### C2 · turn 2 — CHECK.md pass on 389abcf, review fixes, live capture restored
- Reviewer pass over `afb383d..389abcf`. The port itself held up: region maths, fallback
  ordering, nullopt paths, compare-and-skip `update_fov` and worker pacing all match the oracle,
  and the tests are substantive (no vacuous asserts).
- **Four defects found and fixed** — all small, two of them real:
  1. `worker.h` used `std::atomic` without `<atomic>` (compiled only transitively).
  2. `gdi.cpp` read `GetLastError()` *after* the cleanup calls, so BitBlt failures reported a
     borrowed error code. Now captured immediately.
  3. `WIN32_LEAN_AND_MEAN`/`NOMINMAX` were defined after project headers in five files — too late
     if any of them ever pulls in `windows.h`. Moved to `clarity_flags`, so ordering cannot be
     got wrong per file again.
  4. `IDXGIOutput::GetDesc` return value was ignored.
- Also changed `AcquireNextFrame(0)` → `(1)`: same nullopt-on-no-new-frame semantics, but empty
  calls fell from **100,964/s to 47/s** with no loss of publish rate.
- **Desktop is reachable again** (it was not during the previous turn). Live numbers recorded:
  DXGI **132 fps**, GDI **98 fps** at 240×240 / 128×128, worker holding its 144 fps config.
- Gate: build clean (no warnings), ctest 13/13, live test 867 checks.
- Next: SendInput backend + its byte fixture.

### C2 · turn 1 — capture core
- Ported `Capture` (oracle main.py:1148-1230) and `CaptureWorker` (:1233-1284):
  `client/payload/capture/{capture,dxgi,gdi,worker}` + `_console_alert` (:48-77) in
  `client/core/dxgi.{h,cpp}`. Region maths including the odd-`fov_size` rounding
  (side = `2*(fov//2)`), screen-metrics cached once, `update_fov` compare-and-skip,
  `capture()` → nullopt (never throws), worker publishes `(seq, frame)` under a
  condition variable and paces to `capture_fps`; the consumer only waits. Sleeps use
  ceil-to-ms `Sleep` against the runtime's `timeBeginPeriod(1)` (:2245-2252), which C4 owns.
- Tests: `tests/unit/capture_test.cpp` (region maths over odd sizes, frame layout,
  fallback alert text asserted line-for-line, unknown backend, error path, close
  idempotence, pacing ~60 fps, stalled capture → `wait_frame` timeout, `stop()`
  wakes waiters, published-frame immutability) and `tests/unit/capture_live_test.cpp`
  (real DXGI + GDI + worker; **SKIPs** with a clear line when no accessible desktop).
- ctest 13/13 green. Two test-side bugs fixed on the way (fakes owned by the Capture but
  observed after close; a fresh ConfigManager defaults `fov_size` to 480 so worker tests
  must pin it — the rebuild itself is correct oracle behaviour).
- Next: input backends per HANDOFF order, byte fixtures via `tools/oracle_dump.py`.

### C1 · turn 3 — C1 CLOSED
- Ported the last four C1 modules with fixtures: `client/core/model_crypto` (AES-256-CBC +
  PKCS#7 via BCrypt — no OpenCV, no extra dependency), `client/payload/detect/postprocess`
  (NMS + both output layouts), `client/payload/detect/track` (stickiness), and
  `client/payload/aim/autofire` (click state machine).
- `autofire` returns a bool instead of calling the backend, so the state machine is testable
  without an input device. Same click sequence.
- R1 (curved mouse path) de-scoped from C1 by **D15** — it is new behaviour, not a port, and
  belongs in C4 where it can be judged live.
- **Gate: PASSED** — ctest 11/11.
- Three bugs found by the fixtures, all real:
  1. my PKCS#7 test vector was itself invalid (13 pad bytes marked as 16);
  2. the raw-YOLO port indexed anchor-major while the network emits channel-major;
  3. the autofire dumper forgot to patch `perf_counter`, so the oracle ran the whole sequence in
     microseconds and never reached the 55 ms settle delay — every step recorded "no fire".
     A test that passes against a fixture that never fires anything would have been worthless.
- Next: C2 capture (see `HANDOFF.md`).

### C1 · turn 2 — colour, keycodes, hwid
- `client/core/colour` + `core/keycodes` + `core/hwid` ported, each with a parity fixture.
- hwid: wmic replaced with native reads (SMBIOS type-2 serial, CPUID leaf 1) but the
  fingerprint is byte-identical — matters because a changed fingerprint silently invalidates
  every existing device binding.
- keycodes: whole oracle table (incl. generated f/digit/letter ranges), the same lower/strip
  normalisation, and the exact mouse-name set. No `keyboard` library, so no WH_KEYBOARD_LL hook.
- 249 checks across the two suites; ctest 7/7.
- Self-inflicted bug fixed: `vk_table()` returned string_views into a local vector that died with
  the initialiser → garbage names. Now owns its strings.
- Next: model decryption, tracker, autofire, box suppression.

### C1 · turn 1 — config ported
- `client/core/config.{h,cpp}`: full 59-field port with identical schema, defaults and dataclass
  field order, plus python-matching coercion (`bool()` truthiness, `int()` truncation toward zero,
  `float()` parsing, un-coercible keeps the default and is *reported*).
- Field table is data-driven (name/kind/offset) so fixtures assert generically and the future
  settings UI has one source of truth.
- `tests/parity/config_parity.cpp` → **255 checks green**.
- Test plumbing moved into `check.h`: `check::setup()` and `check::guard(fn)`.
- Windows gotcha: `std::filesystem::remove` fails while an `ifstream` is still open.
- Gate: ctest 5/5.

### C0 · turn 4 — C0 CLOSED
- Toolchain pinned and fetched: Qt 6.8.3 (`qtbase`+`qtsvg` only), **onnxruntime 1.23.0 +
  DirectML 1.15.4 to match the oracle's python wheel exactly** (parity is meaningless against a
  different runtime build). DirectML moved to NuGet after ORT 1.21 — the old zip URL was dead.
- `protocol/vectors/` generated by `tools/protocol_vectors.py` (standalone, uses `cryptography`,
  not either implementation) and asserted by `tests/unit/protocol_vectors_test.cpp` — 48 checks.
- `client/core/crypto.cpp` (libsodium wrappers). Nothing hand-rolled.
- **Gate: PASSED** — build clean, ctest 4/4, `parity.ps1` green.

### C0 · turn 3 — reference assessment
- `docs/REFERENCE_NOTES.md`. D13 (references are read, not vendored — their Commons-Clause licence
  has no base licence attached), D14 (DirectML now, CUDA optional later).

### C0 · turn 2 — gate met
- vcpkg bootstrapped. **devkitPro's msys2 cmake shadows the real one on PATH** and has no VS
  generator; both scripts now fix PATH themselves.
- Loader→payload handshake verified end-to-end.
- Found + reproduced a real oracle GUI bug (PARITY P1, `tools/probe_nav_revisit.py`).
- `protocol/spec.md` frozen for v1. Gate: `parity.ps1` green, 3/3.

### C0 · turn 1
- Created `lnnrlol/clarity-v3-cpp`; wrote `PLAN.md`, `CHECK.md`, this file.
- Python oracle repo `lnnrlol/clarity-v3-python` created and pushed (167 MB, models included).

---

## Notes / gotchas discovered

- The Python tree was **not** under version control before this project — anything referencing
  "known good Python state" means the commit in `clarity-v3-python` `main`, not a working folder.
- `%LOCALAPPDATA%` for the dependency cache (D8) exists because the Python build's "panic" button
  deletes the program's own folder — an app-local cache would be wiped with it.
- **Do not let PowerShell write markdown here.** `Set-Content` (ANSI) plus a UTF-8 rewrite
  double-encodes it. Use the editor, or a Python script with explicit `encoding="utf-8"`.
- A test can pass against a fixture that contains no events (see C1 turn 3, autofire). Check that
  a new fixture actually exercises the branches before trusting a green run.
- Destructors that free what a test observes: keep the observation state outside the object
  (see C2 turn 4, serial).
