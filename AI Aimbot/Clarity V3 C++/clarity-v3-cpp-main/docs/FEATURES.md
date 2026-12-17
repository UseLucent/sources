# Feature inventory

Everything the Python client does, lifted from the shipped tree so nothing is silently dropped in
the port. Status: `todo` · `wip` · `done`. This is the checklist `PROGRESS.md` points at and the
reason a review can say "you missed X".

Source of truth for *behaviour* is always the pinned oracle, not this file. This file's job is
completeness, not precision.

---

## A · Menu — page by page

### A1 · Aim page
- [ ] Aim Assist module (enable toggle)
  - [ ] Aim Hotkey (rebindable key capture; mouse buttons allowed)
  - [ ] Aim Bone — head / neck / torso / custom
  - [ ] Custom Offset slider (only visible when bone = custom)
  - [ ] Regular FOV slider
  - [ ] ADS FOV slider
  - [ ] Regular Strength slider
  - [ ] ADS Strength slider
  - [ ] Smoothing slider
  - [ ] Long info tooltip text
- [ ] Target Click module (enable toggle) — hotkey, delay slider, info text
- [ ] FOV Circle module (toggle) — outline toggle, colour picker, info text

### A2 · Input page
- [ ] Input Backend module — backend dropdown (6 options)
  - [ ] conditional rows: DS4 IP / port / sensitivity / passthrough / controller index
  - [ ] serial COM-port row with live rescan (only for serial backends)
  - [ ] warning note for the virtual-USB backend
  - [ ] changing backend bounces the runtime loop
- [ ] port list enumerated from the system, saved value kept selectable if absent

### A3 · Visuals page
- [ ] Live viewer module (toggle) — viewer FPS slider
- [ ] Crosshair module (toggle) — size slider, colour picker
- [ ] Target Boxes module (toggle) — corner-style toggle, outline toggle, colour picker
- [ ] Target Tracers module (toggle) — from combo, to combo, outline toggle, colour picker
- [ ] performance/caveats note block

### A4 · Misc page
- [ ] Detection Model module — model file dropdown (live folder scan), minimum-confidence slider,
      inference-device combo; changing the model restarts the loop
- [ ] Capture module — capture FPS slider, capture backend combo (restart-on-change), caveat note
- [ ] Ignore-own-player module (toggle)
- [ ] Capture-exclusion ("streamproof") module (toggle) — applies to menu, overlay and viewer
- [ ] Panic module — panic key capture + destructive warning

### A5 · Configs page
- [ ] preset list (JSON files in `extra/configs`, skipping `!`-prefixed and `config.json`)
- [ ] Load / Update / Create with a name field and status line
- [ ] "how it works" info card
- [ ] listing refreshes when the page is revisited

### A6 · Settings page
- [ ] Runtime module — live status text (Running / Stopped)
- [ ] Menu module — menu show/hide key capture
- [ ] Log module — read-only log pane, capped history
- [ ] links card

---

## B · Window chrome & global behaviour

- [ ] frameless translucent rounded window, drop shadow, acrylic blur behind
- [ ] drag by the top strip
- [ ] wordmark right-aligned in the top strip
- [ ] close button
- [ ] exclusive nav pills with icon re-tinting on hover/active
- [ ] scroll areas with hidden scrollbars and top/bottom fade-out
- [ ] module cards: expandable settings, gear button, enable toggle, title turns accent when on
- [ ] all six pages built lazily on first visit
- [ ] every feature forced off at startup for the session (in-memory; presets on disk untouched)
- [ ] global menu hotkey toggles window visibility (latched, no key repeat)
- [ ] global panic hotkey deletes the program folder and exits
- [ ] Esc closes
- [ ] fonts loaded from `assets/fonts` with fallback chain

---

## C · On-screen overlay (always-on-top, click-through)

- [ ] FOV circle (radius from active FOV, follows ADS switch) + optional black outline
- [ ] target boxes, rounded, colour by locked/unlocked, optional corner style, optional outline
- [ ] tracer to locked target (from centre or screen bottom, to bone or box bottom)
- [ ] crosshair plus, size + colour
- [ ] DPI-aware mapping between capture pixels and screen pixels
- [ ] repaint rate follows the overlay FPS setting
- [ ] excluded from screen capture when the streamproof toggle is on
- [ ] independent of the menu window (can be on while the menu is hidden)

## D · Live viewer window

- [ ] separate frameless window, draggable, own close button
- [ ] shows the annotated feed: boxes, confidence text, locked-target marker
- [ ] poll rate follows the viewer FPS setting
- [ ] rounded corners, correct BGR→RGB conversion
- [ ] survives menu hide/show; closes with the app

---

## E · Engine

### E1 · Capture
- [ ] GPU-compositor capture (fast path), GDI capture (compatibility path)
- [ ] centred square region; region auto-matches the model input size
- [ ] dedicated capture thread; consumer always gets the newest frame, no tearing
- [ ] frame pacing to the configured capture FPS
- [ ] capture-size change picked up live without a restart
- [ ] explicit warning + automatic fallback when the fast path is unavailable

### E2 · Detection
- [ ] encrypted model decryption in memory
- [ ] GPU inference with adapter selection (skip software adapters, pick most VRAM)
- [ ] fallback chain across adapters, then CPU; loud warning on CPU fallback
- [ ] warmup runs before the loop starts
- [ ] fused BGR→RGB + /255 + layout conversion on the fast path
- [ ] letterbox path for mismatched input size
- [ ] two output-format handlers (packed boxes; raw YOLO with class scores)
- [ ] confidence filter, top-N pre-cap, greedy suppression
- [ ] first-frame output-shape diagnostic log

### E3 · Targeting & aim
- [ ] detection→capture space scaling
- [ ] ignore-own-player filter (left of frame, disabled while ADS)
- [ ] target stickiness: same-target preference, switch hysteresis, grace period
- [ ] bone offset from box height (head/neck/torso/custom)
- [ ] FOV gate with separate regular/ADS radii
- [ ] deadzone, response curve, micro-zone gain, smoothing filter
- [ ] seamless reset when the target is lost (no residual movement)
- [ ] separate regular/ADS strength
- [ ] **opt-in curved mouse path** (`aim_path: smooth | curve`): bezier through jittered
      midpoints with a seeded RNG, replacing the straight scaled delta — reference-derived,
      see `docs/REFERENCE_NOTES.md` R1/R3, scheduled at C4 (D15). Default stays `smooth` so
      parity is untouched.

### E4 · Auto-click
- [ ] armed only while its hotkey is held
- [ ] requires the crosshair inside the box for a settle delay
- [ ] one shot per entry; fires through the active input backend
- [ ] non-blocking click (must not stall the aim loop)

### E5 · Input backends
- [ ] Windows mouse API (default, zero setup)
- [ ] virtual game controller over loopback UDP (+ standalone bridge process)
- [ ] controller passthrough: read the physical pad, merge with AI output on one always-live
      virtual pad, gate assist on the physical trigger
- [ ] virtual USB HID device (driver-backed), per-machine randomised vendor/product ids,
      physical-mouse relay, 1 kHz merge pump, health counters
- [ ] three serial-microcontroller dialects (Makcu, Arduino, RP2040/RP2350)
- [ ] graceful fallback to the default backend when the selected one is unavailable

### E6 · Hotkeys
- [ ] key-name → key-code table, plus per-character lookup
- [ ] mouse-button hotkeys including side buttons
- [ ] polling via a cheap per-frame API check, no global keyboard hook
- [ ] held-check helper shared by aim, click and menu

---

## F · Config

- [ ] 50-field schema, identical names and defaults to Python
- [ ] load / save / coerce on read, unknown keys ignored, bad values logged not fatal
- [ ] save debounced from the UI
- [ ] presets: create / load / update against `extra/configs`
- [ ] model path normalised to relative when inside the app folder (see PARITY P3)

## G · Packaging & runtime support

- [ ] single-instance behaviour of the virtual device and server ports
- [ ] driver checks with actionable messages when a backend needs one
- [ ] build stamp shown at startup
- [ ] clean teardown on exit (devices removed, threads joined, sockets closed)
- [ ] first-run dependency fetch with resume + hash verification (C++ only)
- [ ] version gate against the server

## H · Auth (replaces the Python stub)

- [ ] "Login with Discord" only; no key field
- [ ] browser OAuth with state + PKCE, poll for completion
- [ ] token verification: signature, nonce, expiry, device, version
- [ ] 60 s heartbeat, rotating session key, hard fail when the server says no
- [ ] one session per account
- [ ] self-service device reset with cooldown
- [ ] banned/suspended handling with clear messaging
