# Decision log

Append-only. A decision is changed by adding a **new** entry that supersedes the old one â€”
never by editing history. `PLAN.md` section 2 is a summary of this file; on conflict, this file wins.

Format: `D<n> Â· date Â· status (active/superseded) Â· decision Â· why Â· alternatives rejected`

---

## D1 Â· port strategy â€” ACTIVE

**Decision:** Port with strict behavioural parity. The Python implementation is the oracle.
Module-by-module, fixture-by-fixture, verified by automated golden tests.

**Why:** The C++ version replaces something already in users' hands. A "clean rewrite" has no
safety net: any of the ~40 tunable parameters, the tracker's stickiness, the response curve, the
letterbox maths and the per-backend input encoding can drift invisibly, and "feels different" is
the only symptom. Golden fixtures turn that into a red test.

**Alternatives rejected:** clean rewrite (fix bugs while porting) â€” deferred to after parity;
it can be revisited once the fixtures exist and the port is proven.

---

## D2 Â· backend language â€” ACTIVE

**Decision:** The client is C++. The server and the chat bot are **Go**.

**Why:** The server holds the signing key and the app's OAuth secret â€” the crown jewels. Go gives
memory-safe HTTP parsing, Ed25519/HMAC/AES/TLS in the standard library, and a single static
binary with no runtime to patch. The client must be C++ regardless. The client/server contract is
bound by checked-in golden vectors, so two languages cannot silently drift; CI fails instead.

**Alternatives rejected:** all-C++ backend (fewer languages, but hand-rolled HTTP parsing,
more code we own, and a much less battle-tested chat library); Python/JS backend (largest
dependency and supply-chain surface, needs an interpreter on the server).

**Reversibility:** high. The wire format (`protocol/`) is the interface; the backend language
can change without touching the client.

---

## D3 Â· drop OpenCV â€” ACTIVE

**Decision:** No OpenCV in the C++ build.

**Why:** Exhaustive audit of the Python tree shows OpenCV is used in exactly four places â€”
one rarely-taken resize/letterbox path, the box-suppression routine (~40 lines), drawing into the
preview image (moves to the GUI toolkit), and a legacy preview window that dies in the port.
Total replacement cost â‰ˆ 100 lines. Removing it deletes: the Media Foundation hard-link that made
the Python build crash on debloated Windows, the three no-op stub DLLs that worked around it, the
C++ runtime bundling dance, and ~40 MB.

**Alternatives rejected:** keep it for convenience â€” reintroduces the exact failure class the port
is meant to eliminate.

---

## D4 Â· HTTP stack â€” ACTIVE

**Decision:** WinHTTP (native), not libcurl.

**Why:** Zero shipped DLLs, native TLS, certificate pinning by hashing the public key from the
server certificate context â€” functionally identical to the libcurl pinning option. The client
talks to five endpoints, all simple.

**Cost accepted:** redirect handling is manual; CA trust comes from the Windows store.

---

## D5 Â· compiler / build â€” ACTIVE

**Decision:** MSVC only (VS 2022/2026), CMake + Ninja, dependencies via vcpkg manifest mode.
MinGW is available on the dev machine but unused.

**Why:** The prebuilt GPU runtime and the prebuilt Qt6 binaries are both MSVC. Mixing runtimes
means rebuilding half the dependency stack for no benefit.

---

## D6 Â· loader/payload split from day one â€” ACTIVE

**Decision:** The CMake project produces a separate small loader and a payload DLL from the very
first commit. During the port the loader is a thin stub; the boundary is never retrofitted.

**Why:** The boundary is load-bearing (it is what makes the design valuable â€” the payload cannot
work without a live authenticated loader) and it constrains the loader's dependency set. Adding
it later means auditing every already-written module for what it may link against.

---

## D7 Â· tiered dependencies â€” ACTIVE

**Decision:** Big/unchanging dependencies (GPU runtime, GUI toolkit runtime, device helper DLL,
models) are downloaded once, cached on disk as plain files, and hash-verified. The per-launch
payload stays small and is the only thing fetched repeatedly.

**Why:** Ships ~375 MB today. Measured: ~176 MB one-time, ~600 KB loader, ~2 MB payload. Also
matches the principle that redistributable vendor material has nothing to protect and should not
be re-encrypted every launch.

---

## D8 Â· cache location â€” ACTIVE

**Decision:** The Tier 1 cache lives in `%LOCALAPPDATA%\Clarity\deps\<version>\`, not next to
the executable.

**Why:** The Python build's "panic" feature deletes the folder the executable sits in. With an
app-local cache, one panic costs the user a 176 MB re-download. In `%LOCALAPPDATA%` the wipe is
cheap and correct, and the cache survives upgrades.

---

## D9 Â· loader UI toolkit â€” ACTIVE

**Decision:** The loader's login window is native Win32 + Direct2D/DirectWrite. Qt6 is a Tier 1
dependency used by the **payload** only.

**Why:** Makes "small loader" literally true (~600 KB, zero shipped dependencies, nothing to
resolve before the deps are downloaded). The login screen is three elements: wordmark, one
button, one status line. The full menu keeps Qt6 where its cost is already paid.

**Note:** the acrilic/blur effect the Python version uses is a documented window-composition call,
reproducible natively.

---

## D10 Â· config compatibility â€” ACTIVE

**Decision:** Same config schema, same values, same file locations as the Python build.

**Why:** A user can drop the C++ build over an existing install and A/B them in-game on identical
settings â€” which is also the C4 gate. Presets stay interchangeable.

**Rule:** a schema change is a declared breaking change, recorded here, not a quiet edit.

---

## D11 Â· commit cadence â€” ACTIVE

**Decision:** Commit and push at the end of every work turn. One commit per turn, message
prefixed with the phase (`C1: ...`).

**Why:** Durable, reviewable history; cheap rollback; the external reviewer works on diffs.

---

## D12 Â· GUI toolkit for the menu â€” ACTIVE

**Decision:** Qt6 (C++), dynamically linked from the Tier 1 cache.

**Why:** The Python menu is ~3,100 lines of Qt widgets with the visual design encoded in
stylesheets and custom paint code; a C++ Qt port is close to a 1:1 translation, which is the
cheapest path to an identical-looking result. Rendering toolkit choice is invisible to the game
since the app is fully external.

**Alternatives rejected:** Dear ImGui (much smaller, but the styled menu would be redrawn from
scratch and would not match); Win32/Direct2D for everything (smallest, but the most hand-written
widget code).

**Licence:** Qt is LGPL when dynamically linked â€” same situation as the current Python build.

---

## D13 Â· reference repositories are read, not vendored â€” ACTIVE

**Decision:** Third-party cheat sources (starting with `rangeeee/Fortnite-Neural-Network-Cheat`)
are used as **references**. Ideas are reimplemented cleanly; code is only copied verbatim if the
licence is compatible and the copy is attributed here.

**Why:** that repo's `LICENSE` is an 890-byte Commons Clause text with no base licence attached
(the "as defined below" it refers to is missing). Commons Clause removes the right to *sell*
software whose value derives substantially from it â€” and we intend to sell. A clean
reimplementation of techniques (bezier paths, gaussian jitter) is not covered by it at all.

**Consequence:** every adopted idea is listed in `docs/REFERENCE_NOTES.md` with its origin.

---

## D14 Â· stay on DirectML; CUDA is an optional later profile â€” ACTIVE

**Decision:** Ship ONNX Runtime + DirectML as the only inference dependency for v1. A CUDA
execution-provider profile for NVIDIA cards is a possible **later, opt-in** addition selected at
runtime by GPU vendor â€” not part of C0â€“C4.

**Why:** DirectML works on every vendor and is already proven in the Python build. The reference
repo's NVIDIA-only speed comes mostly from (1) having no Python, which the port gets for free, and
(2) a 6 M-parameter model, not from CUDA specifically. CUDA would buy a second-order gain while
adding a ~180â€“700 MB dependency and a custom OpenCV or a second ORT build.

**Revisit at:** after C4, once real inference timings exist. Measure before committing â€” an
optional download that pushes first-run setup past ~200 MB needs justifying.

**Alternatives rejected:** OpenCV-CUDA like the reference (re-introduces OpenCV, which D3 removed);
TensorRT (best speed, most work, per-GPU engine builds).

---

## D15 · curved mouse path deferred to C4 — ACTIVE

**Decision:** The bezier/gaussian mouse path from the reference repo (R1) does **not** go into
C1. It lands at C4, wired into the runtime loop, and stays opt-in (im_path: smooth|curve,
default smooth).

**Why:** C1's gate is "every ported module has a fixture green". The curve is new behaviour, not
a port, so including it muddies that gate - and it can't be judged without a live loop anyway.
Keeping it out means the C1 gate proves parity and nothing else.

**Supersedes:** the C1 scope line in PLAN.md (revision logged there).

---
---

## D16 · RP2040/RP2350 use raw HID, not serial — ACTIVE

**Decision:** the `rp2040` backend is the raw-HID transport ported from Clarity Makcu V2.2.
It deviates from the clarity-v3 oracle, whose RP2040 backend writes `"dx,dy\n"` to a COM port.

**Why:** a vendor HID interface removes the entire COM-port failure class — no enumeration, no
stale port list after a replug, no CDC stalls — and the same firmware/wire format serves both
the RP2040 and RP2350. The integration was already proven in the V2.2 tree, so this is adopting
existing work rather than inventing a protocol.

**Consequences:**
- `rp2040_port` stays in the config schema (D10) but is no longer read for this backend; the
  serial `RP2040Backend` class is kept for reference and for anyone still on serial firmware.
- Discovery is by vendor usage page `0xFF00` / usage `0x01`, never VID/PID; known ids only rank
  candidates. So a reflash that changes the id keeps working.
- Writes are fail-soft: a failure drops the handle and reopening is throttled to 1 s, so a USB
  hiccup cannot kill the aim loop.

**Supersedes:** the serial implication of PARITY row E7 for RP2040 only.

---

## D17 · the model AES key stays hardcoded until C7 — ACTIVE, temporary

**Decision:** `MODEL_KEY_HEX` in `client/core/model_crypto.h` stays a compiled-in constant.
The shipped `.onnx` files are AES-256-CBC encrypted with it.

**Why:** the key has to be somewhere for the loader to decrypt models before the auth path
exists, and the oracle hardcodes it identically. Moving it early would mean inventing the
delivery format ahead of the protocol work.

**Not protected by this:** anyone with the binary has the key, so a leaked model file is
readable. That is accepted for now.

**Moves at C7:** the per-session payload key (protocol §4/§6) supersedes it - the model key
(or the models themselves) is fetched/decrypted under the live session instead.

**Note for the next agent:** do not treat the constant as a secret and do not "improve" it into
a build-time secret before C7; the key must keep matching the existing encrypted files.

---

## D18 · `aim_path` is a C++-only config field — ACTIVE, temporary

**Decision:** the config schema carries one field the oracle does not: `aim_path`
(`smooth` | `curve`, default `smooth`). `smooth` is the oracle's EMA path; `curve` selects R1.

**Why:** R1 has to be reachable without editing code, and D10 says the schema is shared. Adding
the field is additive - an oracle build ignores an unknown key, and the C++ loader keeps its
default when the key is absent.

**Consequence:** `config_defaults` parity now allows extras, but only from an explicit
allowlist in `tests/parity/config_parity.cpp`; every oracle field must still exist and match,
so accidental additions are still caught.

**Remove this note** once the oracle gains the field, and drop the allowlist entry.
