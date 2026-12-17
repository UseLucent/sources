# Prompt — next agent

Paste everything below this line into a fresh session.

---

You are taking over an in-progress C++ port in `C:\Users\lnnr\Documents\clarity c++`
(remote: `lnnrlol/clarity-v3-cpp`, private). You have no memory of the previous session; everything
you need is in the repo. Read before writing any code.

## Read, in this order

1. `HANDOFF.md` — context, rules, the traps that have already cost time here
2. `PLAN.md` — the phase plan and the gate for each phase
3. `PROGRESS.md` — exact current state (C1 closed, C2 next)
4. `docs/DECISIONS.md` — 15 binding decisions
5. `docs/PARITY.md` — module status and the fixture format
6. `oracle/source/main.py` — the reference for what you are about to port

## The rule that governs everything

`oracle/` is a pinned Python implementation and the **behavioural truth**. The C++ must match it,
module by module, proven by fixtures. "Cleaner" is not a reason to differ; a mismatch is a bug in
your code. If a deviation is genuinely right, add a `docs/DECISIONS.md` entry first.

## Your task: phase C2 — platform layer

Capture first. Nothing in C2 touches the neural network or the network stack.

1. `client/payload/capture/dxgi.cpp` — Desktop Duplication. Port `Capture`
   (`oracle/source/main.py:1148-1230`) and `CaptureWorker` (`:1233-1284`) faithfully:
   - centred square region of side `fov_size` on the primary display
   - region rebuilt only when `fov_size` changes; `update_fov` is compare-and-skip
   - no new frame returns `nullopt`, never throws
   - the worker publishes `(seq, frame)` under a condition variable; the consumer waits for a new
     seq and never sleeps to pace. **The worker paces to `capture_fps`.**
2. `client/payload/capture/gdi.cpp` — `BitBlt` + `GetDIBits` fallback, selected when DXGI fails.
   Reproduce the oracle's loud warning (`_console_alert`, `:48-77`); a silent downgrade to the slow
   path is a real user-facing bug.
3. Tests: frame dimensions/layout, region maths across odd `fov_size` values, pacing, and that a
   stalled capture makes `wait_frame` time out rather than block forever.

Then the input backends, in this order: SendInput, serial (three dialects), UDP virtual pad,
virtual USB. Each has an oracle fixture shape: record the bytes the Python backend emits for a
fixed call sequence, assert byte equality against the C++ side.

Do not start C3 (inference) or C5 (GUI).

## Build and test

```powershell
. .\tools\dev-shell.ps1
cmake --preset default
cmake --build build/default
ctest --test-dir build/default --output-on-failure
.\tools\parity.ps1          # full gate
```

`cmake` on PATH is devkitPro's msys2 build and cannot generate VS projects; the real one is
`C:\Program Files\CMake\bin\cmake.exe` and both scripts prepend it themselves. Qt, onnxruntime,
DirectML, libsodium, spdlog and nlohmann_json are already fetched. **Do not bump the onnxruntime
or DirectML versions** — they are pinned to the oracle's Python wheel so inference parity stays
meaningful.

## Rules

- Commit and push at the end of every turn, message prefixed `C2:`.
- Update `PROGRESS.md` every turn: Now / Next / Blocked, tick the checklist, add a session-log line.
  It must be true, not aspirational.
- Run the gate before closing the phase and paste the result into the log.
- Cite the oracle line in a comment for every ported block, as the existing ports do.
- Never hand-edit `tests/parity/fixtures/` or `protocol/vectors/`; the two generator scripts own them.
- Write markdown with the editor, not PowerShell `Set-Content` (it mangles non-ASCII).

## Traps already paid for — do not rediscover them

- A failing test in Debug shows a modal "Debug Error!" dialog with **empty stderr**, which looks
  exactly like a hang. `check::setup()` fixes this: call it first in `main()` and wrap the body in
  `check::guard(run)`. Never remove it.
- `std::filesystem::remove` fails while an `ifstream` holds the file. Close, then remove with the
  `error_code` overload.
- A static table returning `string_view`s into a dead local produced garbage for an entire run.
  Use owning types in anything static.
- A fixture containing no events passes trivially. Confirm a new fixture exercises real branches
  before trusting a green suite — this happened once in C1.

## Done means

Capture rate at least equal to the Python build on the same machine, every input backend emitting
byte-identical payloads for the same fixed call sequence, no `WH_KEYBOARD_LL` hook installed, and
`ctest` fully green. Then update `PROGRESS.md`, commit, push.

Start by replying with: what C2 requires, your first three steps, and anything in `HANDOFF.md`
you need clarified.
