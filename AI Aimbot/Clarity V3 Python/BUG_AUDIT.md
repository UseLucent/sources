# Clarity V3 — Bug Audit

Audit of `source/main.py`, `source/main_newgui.py`, `source/ds4_listener.py`, build scripts.
Nothing below is fixed yet **except** items marked `[DONE]` (the DS4/build/instrumentation
work already delivered). Awaiting go-ahead before touching the rest.

Severity: 🔴 critical · 🟠 high · 🟡 medium · ⚪ low/smell

### ✅ Fixed in this pass (High + Medium + start.bat)
- **#1** cv2 DLL — TRUE root cause: cv2.pyd hard-links **Windows Media Foundation** (`MFPlat/MF/MFReadWrite`), missing on the test PC (debloated Win11, Windows Update disabled so Media Feature Pack install failed with err 1058). **Final fix = MF-independent build:** no-op stub `mfplat.dll`/`mf.dll`/`mfreadwrite.dll` in `source/mf_stubs/` (13 MSMF symbols → E_NOTIMPL) shipped next to `cv2.pyd`; cv2's loader finds them in its own dir, so cv2 loads with zero MF on the OS. Safe — Clarity never uses cv2 video I/O (capture = mss/bettercam). Verified cv2 loads the stub + core ops work. installs.bat also installs VC++ redist (onnxruntime) + ViGEmBus (fixed invocation) + warns if MF missing. Build output moved `ship/v3` → `ship`.
- **#2** DPI — overlay coords + FOV radius now divided by `devicePixelRatioF()` (correct at any scaling).
- **#3** preset load now calls `_restart_runtime()`.
- **#4** input_backend + capture_backend use `RestartComboRow` (bounce on change); `capture_fps` now re-read live in the loop.
- **#5** bettercam uses `grab(region=…)` (+ robust `release()` on close).
- **#6** removed the stale-cfg DS4 hook; the runtime bounce now (re)starts/stops the listener correctly.
- **#7** `regular_fov`/`ads_fov` defaults are floats now.
- **#8** NeuralViewer polls at `overlay_fps` instead of a fixed 10 Hz.
- **#20** `source/start.bat` launches `main_newgui.py`.
- **#21 (new, in-game bug)** DS4 aim "just drifted up": `_apply` scaled the stick to the Xbox ±32767 range, but vgamepad's DS4 stick is 0..255 with **128 = centre**, so neutral (0,0) = `bThumbRY 0` = full up. Now uses `right_joystick_float(-1..1)` (maps to 128±127). Fixed in `main_newgui.py` + `ds4_listener.py`.
- **#22 (new feature)** DS4 **controller passthrough** mode (EZAIM-style): reads the player's physical XInput pad via pygame and re-emits it + AI aim on ONE always-live virtual **Xbox 360** pad → no KBM/controller flicker. Aim gated by physical **L2**. Enumerates the physical pad before creating the virtual one (no feedback loop). New config `ds4_passthrough`/`ds4_pass_index` + GUI toggle; build now bundles pygame. Needs HidHide on the user PC to hide the real pad.
- Still open: ⚪ low/smell items #9–#19 (auth intentional).

---

## 🔴 1. Runtime thread dies silently — root of "FOV gone / viewer blank / can't tell if running"
- **Where:** `main.py` `RuntimeThread.run()`
- **Symptom:** Log shows `[GUI] starting detection loop…` and status "Running", but **no `[Runtime]` lines ever**, no FOV, blank neural viewer, no detections. DS4 works (separate thread).
- **Cause:** `run()` did `import cv2` / `import numpy` and full setup with no guard; any failure killed the thread before its first log. Model-load failure also `return`ed without telling the GUI, so status stayed stuck on "Running".
- **Status:** `[ROOT CAUSE CONFIRMED via instrumentation]` The runtime log now shows:
  `[Runtime] FATAL — loop crashed: DLL load failed while importing cv2: The specified module could not be found.`
  So `import cv2` fails on the test machine: `cv2.pyd` can't load a dependency DLL. On a clean Windows machine this is the **Microsoft Visual C++ Redistributable** (`vcruntime140.dll` / `vcruntime140_1.dll` / `msvcp140.dll`), which opencv (and onnxruntime) require.
- **Two contributing facts:**
  1. The build being tested (`Downloads\…\MAIN_N~2.DIS`) is **not** the `ship/v3` Nuitka build on this machine — it has a full `cv2/__init__.py` + `bootstrap()` + `imp.py` layout and does **not** bundle the VC++ runtime DLLs. The `ship/v3` build *does* bundle `vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140.dll`, `msvcp140_1.dll` and uses a collapsed `cv2/cv2.pyd`.
  2. The test machine most likely lacks the VC++ 2015–2022 Redistributable entirely.
- **Fix options:**
  - (a) Run the `ship/v3` build (bundles the runtime) instead of the Downloads build; **and/or**
  - (b) add a VC++ Redistributable download+install to `installs.bat` (robust for every machine — recommended, since onnxruntime needs it too).
  - Quick confirmation: install `vc_redist.x64.exe` on the test machine and re-run — cv2 should then import.
- **Status:** `[FIXED]` `installs.bat` now installs the VC++ 2015-2022 x64 Redistributable (ahead of the ViGEmBus step) and the updated copy is in `ship/v3/main_newgui.dist`. That dist also already bundles `vcruntime140.dll` / `vcruntime140_1.dll` / `msvcp140.dll`. **Action for the user:** re-zip the *current* `ship/v3/main_newgui.dist` (the previously tested `MAIN_N~2.DIS` was an older build missing the runtime), then on the other PC run `installs.bat` before `run.bat`.
- The instrumentation itself (FATAL/traceback/heartbeat/provider log) stays — it's what surfaced this and will catch future silent deaths.

## 🟠 2. ESP overlay (FOV circle / boxes / tracers) misaligned on scaled displays
- **Where:** `main.py:442` `Capture.get_region()` (uses `GetSystemMetrics`, physical px) vs `EspOverlay` (Qt logical px).
- **Cause:** No DPI-awareness is set anywhere. PySide6/Qt6 defaults the process to per-monitor DPI-aware, so Qt draws in *logical* pixels while capture math uses *physical* pixels.
- **Impact:** On any monitor scaling ≠ 100%, the FOV circle and boxes are offset/wrong-sized relative to the real capture area. Aim itself still works (all physical internally). Likely fine at 100%, broken at 125/150%.
- **Fix idea:** Either declare a consistent DPI mode (`SetProcessDpiAwarenessContext`) or convert overlay draw coords by `devicePixelRatio`.

## 🟠 3. Loading a config preset doesn't restart the runtime
- **Where:** `main_newgui.py:2175` `_preset_load()` → calls `refresh_all()` but never `_restart_runtime()`.
- **Impact:** A preset that changes `model_path`, `capture_backend`, or `input_backend` doesn't actually take effect until the user manually switches the Model combo (the only thing that calls `_restart_runtime`). Live-tunable values (fov, thresholds, aim) do update. Contributes to "have to switch models to turn stuff on."

## 🟠 4. Changing Input Backend / Capture Backend doesn't apply live
- **Where:** `main_newgui.py` — only the **Model** combo (`:2046`) calls `_restart_runtime()`.
- **Impact:** Switching `capture_backend` (mss↔bettercam) or `input_backend` in the UI doesn't reload the runtime, so it silently keeps the old backend until a model switch / relaunch.

## 🟠 5. bettercam capture backend is fully broken
- **Where:** `main.py:461` `return self._cap.get_frame(self.fov_size)`.
- **Cause:** bettercam has **no `get_frame()` method** (only `grab(region)` / `get_latest_frame()` after `start()`), and `bettercam.create()` here is never `.start()`ed.
- **Impact:** Selecting the bettercam backend → `AttributeError` every frame → caught → `None` → zero detections/overlay. Only mss works today.

## 🟡 6. DS4 live-switch hook reads stale config (introduced in my in-flight change)
- **Where:** `main_newgui.py:1958` (my `_vis` addition) + `ComboRow._on_change:854`.
- **Cause:** `_on_change` does `update_cfg(...)` (debounced, not flushed) *then* `_extra(text)`. My `_maybe_start_ds4_listener()` reads `cfg.get()`, which still holds the **old** backend, so the guard bails.
- **Impact:** Selecting `ds4_rewasd` live won't start the listener until the debounce flush. **Launch path is unaffected** (saved value already flushed) — so DS4 still works on startup, the enhancement is just inert. Needs to act on `text`/flush first.

## 🟡 7. Config float fields defaulted to int literals → fractional values truncated
- **Where:** `main.py:36-37` `regular_fov: float = 160`, `ads_fov: float = 80`; coercion at `main.py:99-114`.
- **Cause:** `ConfigManager._apply` coerces each incoming value to `type(current_value)`. Because the defaults are int literals, these "float" fields load as `int`, truncating any decimal (e.g. `160.7 → 160`).
- **Impact:** Low (FOV is usually whole px) but a real type bug; any saved fractional FOV silently rounds.

## 🟡 8. "Viewer FPS" slider barely affects the viewer
- **Where:** `main_newgui.py:1644` NeuralViewer timer fixed at `100 ms` (10 fps) vs `overlay_fps` slider 15–144 (`:1990`).
- **Impact:** The viewer polls at ~10 fps regardless of the slider; only the publish side is throttled by `overlay_fps`. Setting it above 10 does little for the actual viewer display.

## ⚪ 9. Auth is fully bypassed
- **Where:** `main_newgui.py:33` `AUTH_REQUIRED = False`; `main.py:191` `AuthClient.login()` returns `True` unconditionally (`# TODO integrate real KeyAuth`).
- **Note:** Fine if this is a free/dev build; flagging because the KeyAuth config fields + `KeyWindow` imply it's meant to gate.

## ⚪ 10. Dead code bloats the binary
- **Where:** `main.py:~900-1587` — a whole legacy PySide `MainWindow` GUI + `main()` + `__main__`, unused by the shipped `main_newgui` entry. Compiled in regardless.

## ⚪ 11. `np` is monkey-injected into main.py's namespace
- **Where:** `main_newgui.py:162` `_core.np = _np`; `main.py` uses module-global `np` (e.g. `Inference`, `postprocess`) but never `import numpy as np` at module scope.
- **Impact:** Works in-app only because the GUI injects it. Running `main.py` standalone → `NameError`. Fragile coupling.

## ⚪ 12. `get_hwid()` relies on `wmic`
- **Where:** `main.py:170-177`. `wmic` is deprecated and absent on newer Windows 11 → falls back to `"UNKNOWN-HWID"`; `shell=True` can flash console windows.

## ⚪ 13. Panic self-destruct has large blast radius
- **Where:** `main_newgui.py:2333` `_panic()` → `rmdir /s /q` on `Path(sys.executable).parent` (frozen).
- **Note:** Intentional feature, but it wipes the entire folder the exe sits in. If the exe is ever placed loose in a populated folder (e.g. Downloads root), it deletes siblings too.

## ⚪ 14. `DS4RewasdBackend.reset()` permanently kills its socket
- **Where:** `main.py:311-318` closes the socket and sets `_sock=None` with no reconnect. Only called on cleanup today, so low risk, but any mid-run call silently disables output.

## ⚪ 15. Minor per-frame overhead / robustness
- `Capture.get_region()` calls `GetSystemMetrics` every frame (`main.py:442`).
- `_apply` treats `bool` as `int` subclass — an int-typed field receiving `True` stores `1` (loose but harmless).
- Streamproof uses `winId()` (may realize native handles early) and `WDA_EXCLUDEFROMCAPTURE` needs Win10 2004+ (silently no-ops on older).

## ⚪ 16. Insert/hide only hides the main window, not the neural viewer
- **Where:** `main_newgui.py:2327` `_toggle_visibility()` toggles only `self`. The neural viewer (its own top-level window) stays on screen when you hide the menu. Debatable UX, but a screenshot/stream would still show the viewer after "hiding."

## ⚪ 17. Runtime reads the shared mutable Config without a lock
- **Where:** `RuntimeThread._run_impl` does `c = self.cfg.get()` (returns the *live* object, not a copy) and reads many fields; the GUI mutates that same object in `ConfigManager._apply` under a lock the reader doesn't hold. Worst case is a torn read across fields for one frame (e.g. fov changes mid-frame). No crash; cosmetic.

## ⚪ 18. Auth args mis-mapped
- **Where:** `main_newgui.py:2412` calls `_core.AuthClient(appname, ownerid, url)` but the signature is `AuthClient(app_name, owner_id, secret, version)` (`main.py:181`) — so `keyauth_url` lands in the `secret` slot. Dormant (login is a stub), but wrong if real KeyAuth is wired.

## ⚪ 19. Dev `config.json` observations (not shipped, but noted)
- `capture_backend: "bettercam"` — the dev box is set to the broken backend (see #5).
- `model_path` is an absolute `C:\Users\lnnr\...\fortnite-best.onnx` — non-portable. The shipped build does **not** bundle `config.json`, so end users start from defaults (`mss`, `sendinput`, relative `extra/fortnite.onnx`) — good. But if this config.json is ever copied into a dist, the model load breaks on other machines.

## ⚪ 20. `start.bat` launches the wrong GUI
- **Where:** `source/start.bat` runs `import main; main.main()` → the legacy GUI (#10), while the shipped build runs `main_newgui`. A dev testing via `start.bat` sees a different app than end users. Dev-only.

## Notes / refinements
- **#2 severity confirmed:** at 150% scaling the FOV radius is drawn ~1.5× too large and detection boxes are offset by the scale factor (physical region coords painted in logical space). Fully correct only at 100%. It's currently *masked* by #1 (no frames at all), so it'll surface once the runtime runs.
- **#7 downgraded:** the FOV sliders are int-typed (`{:d}`, step 5), so the UI never emits decimals; only a hand-edited/loaded preset with a fractional `regular_fov`/`ads_fov` would be truncated.

---

## Already delivered this session `[DONE]`
- ViGEmClient.dll now force-bundled (`--include-data-files`) + path-independent DS4 loader → DS4 works.
- Build slimmed 5.1 GB → 372 MB (excluded torch/torchvision/torchaudio/scipy/matplotlib) + fixed the `comtypes.tools` Nuitka crash.
- Runtime instrumentation (item 1) so the real runtime error is now visible.
