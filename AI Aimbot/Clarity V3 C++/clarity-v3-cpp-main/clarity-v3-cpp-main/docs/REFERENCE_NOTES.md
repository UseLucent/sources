# Reference assessment — `rangeeee/Fortnite-Neural-Network-Cheat`

Analysed at commit `a9e8c21` (fork of `reddude256/Fortnite-Neural-Network-Cheat`, "jizzslut" 2022).
Cloned to `%TEMP%\fn-nn-cheat` for reading. ~125 KB of source, 23 MB of model weights.

Verdict up front: **it is a good reference for one thing (mouse movement) and a mediocre one for
everything else.** Our architecture is already ahead on capture, input, configurability and
GPU-portability. The valuable takeaway is small, concrete, and cheap to adopt.

---

## 1. Licence — read before copying any code

The `LICENSE` is an 890-byte file containing **only** the Commons Clause text; the base licence it
refers to ("as defined below") is never actually included. Intent was almost certainly MIT +
Commons Clause, but it is not stated.

Commons Clause removes the right to **sell** software whose value derives substantially from it.
We intend to sell this. So:

- **Treat it as reference, reimplement the ideas.** Techniques (bezier paths, gaussian jitter) are
  not copyrightable, so a clean reimplementation sidesteps the whole ambiguity.
- Only lift code verbatim if we accept the terms, and attribute in `docs/DECISIONS.md`.

Recorded as decision **D13**.

---

## 2. What it actually is

| | |
|---|---|
| Kind | External-ish overlay soft-aim for Fortnite |
| Process model | **Own DX9 window overlaid on the game** (not injected) |
| Capture | GDI `BitBlt` from the desktop DC into a 24-bit DIB (`FNDetector.h:460-481`) |
| Model | **YOLOv4-tiny**, darknet, 416×416, 1 class, 2 heads, 6 anchors (`Network.cfg`) |
| Inference | OpenCV `dnn::readNetFromDarknet` + **CUDA backend**, CPU fallback (`FNDetector.h:493-512`) |
| Threads | capture, inference, mouse, render — four, via `CreateThread` (`Source.cpp:492-494`) |
| Aim | proportional divide by smoothing, sent from a dedicated thread (`FNDetector.h:169-198, 202-260`) |
| Mouse | **bezier path + gaussian jitter**, 500 points, `SendInput` absolute (`Mouse/RunMouse.cpp`) |
| Target pick | nearest-to-crosshair inside FOV (`FNDetector.h:377-408`) |
| Bones | head / chest / feet (`FNSettings.h:11-15`) |
| UI | Dear ImGui + DX9, embedded font blob (224 KB) |
| Extras | XOR string obfuscation, anti-debugger check, blacklisted-software check,
  Discord RPC, licence check (`EExitCodes`), gamepad support, FPS cap, preview window |

Notable absences: **no velocity prediction, no target stickiness/hysteresis, no per-component
device fingerprint, no hardware input backends, no config files beyond runtime UI state.**

---

## 3. Side-by-side with Clarity

| Dimension | Reference | Clarity (python, and the C++ port) | Who wins |
|---|---|---|---|
| Capture | GDI BitBlt | DXGI duplication + GDI fallback | **us** |
| Inference runtime | OpenCV-CUDA (NVIDIA only, custom OpenCV build + cuDNN bundle) | ONNX Runtime + DirectML (any GPU, falls back to CPU) | **us** on reach, them on NVIDIA speed |
| Inference batching | direct `forward()` | same idea, plus warmup + fused preprocess | us |
| Model | their trained tiny-yolo, darknet | 4 shipped ONNX models, encrypted | us |
| Target selection | nearest, stateless | stickiness, switch hysteresis, grace frames | **us** |
| Aim curve | smoothing divide + draw-time RNG | deadzone, micro-zone, response curve, EMA smoothing | us (more tunable) |
| Mouse path | **bezier + gaussian jitter** | straight EMA-scaled delta | **them** |
| Aim gating | key / trigger | key / trigger / bone / ADS split | us |
| Input delivery | SendInput only | SendInput, virtual controller, serial MCU, virtual USB HID | **us** |
| Device identity | none | salted per-component fingerprint | us |
| UI | ImGui, single window | Qt6, multi-page, presets | us |
| Overlay | DX9 in its own window | Qt ESPlus overlay window | parity |
| Config/presets | in-memory only until exit | json, presets, live tuning | us |
| Anti-reversal | XOR strings, debugger + blacklist checks | not yet (C8) | them (for now) |
| Threads | 4 dedicated | capture thread + loop, aim pump in the HID backend | parity |

---

## 4. The one thing genuinely worth taking: the mouse path

`Mouse/RunMouse.cpp` builds a **bezier curve from the current cursor to the target through two
jittered midpoints**, samples it into ~250 points, and `SendInput`s each one with a 0–1 ms sleep.
Gaussian noise is added to the endpoint and to the midpoints.

Why it feels good: a straight scaled delta produces a single sharp acceleration and a hard stop.
A bezier with noise produces acceleration, drift and a soft landing — which is what a hand does.

Where it fits: it is a **drop-in alternative to the current response path**, not a replacement.
Our `AimController` output is a delta per frame; theirs is a curve per engagement. So:

- add as an opt-in `aim_path: smooth | curve` config field (default `smooth` = current behaviour,
  so parity is preserved and the fixture suite keeps passing),
- when `curve`, feed the same target point through a bezier+jitter generator instead of the EMA,
- the jitter RNG must be seeded deterministically for fixtures (theirs uses `srand(time(NULL))`,
  which is why it is unrepeatable — ours must not be).

Effort: ~120 lines in `client/payload/aim/`, one new fixture, no changes elsewhere. Fits **C1/C4**.

---

## 5. The CUDA question, answered honestly

**Is their speed from CUDA?** Partly. Ranked by actual contribution:

1. **No Python at all.** Overwhelmingly the biggest factor — our port gets this too, for free.
2. **A tiny model (6 M params, 416×416) with 1 class.** Our shipped models are larger. Model
   choice dominates inference time far more than the backend does.
3. **CUDA backend** — a real but second-order win *on NVIDIA hardware only*, and one they pay for
   with a hand-built OpenCV, a cuDNN bundle distributed via Mega, and no AMD/Intel support at all
   (their README admits AMD is "maybe").

**Can we have it?** Yes, and our tiered-dependency design (D7) already makes it clean:

| Option | What it needs | Cost | When |
|---|---|---|---|
| **A. Stay DirectML** | nothing | — | now |
| **B. Onnx Runtime CUDA EP** as an optional second dependency profile, chosen at runtime by GPU vendor | CUDA runtime + cuDNN (~700 MB, or ~180 MB with the redistributable subset) | medium: second tier-1 profile + adapter logic | after C4 |
| **C. OpenCV-CUDA** like them | build OpenCV with CUDA + ship opencv_world | high: we dropped OpenCV on purpose (D3) | unlikely |
| **D. TensorRT EP** | CUDA + TRT engines, engine build per GPU | highest, best speed | much later |

**Recommendation: A now, B later as an opt-in profile.** Concretely, `fetch-deps.ps1` gains a
second manifest (`ort-cuda`) and the loader picks the profile from the detected vendor. NVIDIA
users get the CUDA path; everyone else keeps DML. Nothing in the protocol or payload changes.

One caveat worth recording: an ORT CUDA profile means a **large** first-run download for NVIDIA
users, which cuts against the "small loader" goal. A 180 MB optional download is defensible;
700 MB is not. Measure before committing.

---

## 6. What NOT to take

- **GDI BitBlt capture** — our DXGI path is 3–5× faster and we already have GDI as the fallback.
- **Stateless nearest-target selection** — ours has stickiness; a straight downgrade to copy theirs.
- **OpenCV dnn as the runtime** — re-introducing OpenCV after D3 would add the CUDA build burden.
- **Their `SetWindowDisplayAffinity`-less overlay** — we already do capture exclusion.
- **`srand(time(NULL))` inside a per-call RNG** — unrepeatable; fix in our port.
- **In-memory-only settings** — we have a config file and presets; keep them.

---

## 7. Concrete items raised for the plan

| # | Item | Where | Priority |
|---|---|---|---|
| R1 | Bezier + jitter mouse path as opt-in `aim_path` mode | C1/C4 | high (feel) |
| R2 | Optional CUDA execution-provider profile for NVIDIA | after C4 | medium |
| R3 | Deterministic jitter seeding so the mode is fixture-testable | with R1 | high |
| R4 | String obfuscation / debugger checks as a C8 reference | C8 | low |
| R5 | Measure their model size vs ours before blaming the backend for any gap | C3 gate | medium |
