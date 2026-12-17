# Parity matrix

Per-module port status. **A module is not "done" until its fixture is green.**
The Python tree pinned in `oracle/` is the reference; line ranges are from the pinned commit.

Status key: `todo` · `wip` · `ported` (code written) · `verified` (fixture green) · `n/a`

`tools/parity.ps1` regenerates fixtures from the pinned oracle commit and runs every `verified`
row's test. If the oracle submodule is dirty, parity refuses to run.

---

## Engine

| # | Python (oracle/source) | Behaviour | C++ target | Fixture | Status |
|---|---|---|---|---|---|
| E1 | `main.py:48-133` | console alert, GPU adapter pick | `client/core/dxgi.cpp` | `adapter_pick` | **verified** |
| E2 | `main.py:139-255` | config schema + JSON load/save/coerce | `client/core/config.cpp` | `config_defaults`, `config_coerce`, round-trip | **verified** |
| E3 | `main.py:261-286` | AES-256-CBC model decryption | `client/core/model_crypto.cpp` | `model_crypto` (round trip + pad failures) | **verified** |
| E4 | `main.py:292-299` | device fingerprint | `client/core/hwid.cpp` | `hwid` (hash + live SMBIOS/CPUID) | **verified** |
| E5 | `main.py:325-401` | input: Windows mouse API | `client/payload/input/sendinput.cpp` | `sendinput` (whole struct bytes) | **verified** |
| E6 | `main.py:404-453` | input: virtual pad over UDP | `client/payload/input/udp_vpad.cpp` | `udp_vpad` (datagrams + logs) | **verified** |
| E7 | `main.py:456-523` | input: serial microcontroller (Makcu/Arduino); RP2040 moved to raw HID (D16) | `client/payload/input/serial.cpp`, `rawhid.cpp` | `serial`, `rawhid` | **verified** |
| E8 | `main.py:537-1115` | input: virtual USB device + local relay + merge pump | `client/payload/input/usb_hid.cpp` | `usb_hid`, `usb_vidpid`, `usb_rng` (init/clamp/teardown, identity) | **ported** (relay+pump live-tested at the gate) |
| E9 | `main.py:1148-1230` | screen capture, 2 backends | `client/payload/capture/*` | frame bytes, rate | **ported** (mss at parity; DXGI −9 %, see PROGRESS gate) |
| E10 | `main.py:1233-1284` | capture thread + frame handoff | `client/payload/capture/worker.cpp` | seq/notify behaviour | **ported** (invariant tests) |
| E11 | `main.py:1287-1407` | inference session, provider chain, warmup, preprocess | `client/payload/inference/*` | `preprocess` (20 frames), live session | **ported** (rate at gate) |
| E12 | `main.py:1410-1510` | box suppression, 2 output formats | `client/payload/detect/postprocess.cpp` | `postprocess` (clusters, ties, boundary, degenerate) | **verified** |
| E13 | `main.py:1513-1573` | target selection / stickiness | `client/payload/detect/track.cpp` | `tracker_default`, `tracker_eager` | **verified** |
| E14 | `main.py:1576-1615` | aim response (deadzone, micro, curve, smooth) | `client/payload/aim/response.cpp` | delta sequence | todo |
| E15 | `main.py:1618-1625` | colour parse | `client/core/colour.cpp` | hex→bgr table | todo |
| E16 | `main.py:1672-1713` | click-when-on-target state machine | `client/payload/aim/autofire.cpp` | `autofire` (settle/pump/disarm) | **verified** |
| E17 | `main.py:1719-1808` | key naming → key codes, held checks | `client/core/keycodes.cpp` | name→code table | todo |
| E18 | `main.py:2195-2545` | runtime loop wiring | `client/payload/runtime.cpp` | behavioural, in-game | todo |
| E19 | `main.py:1628-1669` | preview annotation drawing | `client/payload/render/annotate.cpp` | `annotate` (pixels, clipping) | **verified** |
| E20 | `main.py:1814-2189` | legacy tab GUI | dropped (superseded) | — | n/a |

## Interface

| # | Python | Behaviour | C++ target | Fixture | Status |
|---|---|---|---|---|---|
| G1 | `main_newgui.py:485-497` | design constants, nav list | `client/gui/theme.h` | — | todo |
| G2 | `main_newgui.py:502-575` | inline SVG icons → pixmap | `client/gui/icons.cpp` | png diff | todo |
| G3 | `main_newgui.py:598-690` | global stylesheet | `client/gui/style.cpp` | screenshot | todo |
| G4 | `main_newgui.py:691-960` | toggle, nav pill, icon btn, pill btn, fades, slider rows | `client/gui/widgets/*` | screenshot | todo |
| G5 | `main_newgui.py:967-1290` | combo/edit/toggle/key-capture rows, colour popup | `client/gui/rows/*` | screenshot | todo |
| G6 | `main_newgui.py:1311-1498` | module card, info card, links card | `client/gui/cards/*` | screenshot | todo |
| G7 | `main_newgui.py:1605-1663` | scroll page + fades | `client/gui/page.cpp` | screenshot | todo |
| G8 | `main_newgui.py:1666-1813` | overlay data channel + on-screen drawing | `client/gui/esp.cpp` | pixel diff | todo |
| G9 | `main_newgui.py:1816-1973` | frame handoff + live viewer window | `client/gui/viewer.cpp` | screenshot | todo |
| G10 | `main_newgui.py:2015-2734` | main window, 6 pages | `client/gui/window.cpp` | screenshot, all pages | todo |
| G11 | `main_newgui.py:2745-2859` | licence window | `client/loader/ui_native.cpp` | screenshot | todo |
| G12 | `main_newgui.py:2914-2958` | global hotkey loop (menu + panic) | `client/loader/hotkeys.cpp` | behaviour | todo |
| G13 | `main_newgui.py:2703-2722` | panic self-delete | `client/loader/panic.cpp` | behaviour | todo |
| G14 | `main_newgui.py:2446-2457` | capture-exclusion flag | `client/core/streamproof.cpp` | behaviour | **verified** |

## Support

| # | Python | Behaviour | C++ target | Status |
|---|---|---|---|---|
| S1 | `ds4_listener.py` (whole) | standalone UDP→virtual pad bridge | merged into `udp_vpad.cpp` + a small standalone target | todo |
| S2 | `main.py:181-319` | login stub, key cache | replaced by `protocol/` + loader | todo |

---

## Known oracle defects to decide on

Recorded here so the port makes a *deliberate* choice rather than an accidental one.
Anything marked **FIX-INTENDED** gets a `DECISIONS.md` entry before C5.

### P1 · `_on_nav` guards are off by one — **FIX-INTENDED**

`main_newgui.py:2153-2163`:

```python
if idx == 5 and page._built:            # comment says "Configs"
    self._build_configs(page, rebuild=True)
...
if idx == 4 and hasattr(self, "_model_row"):
    self._model_row.rescan()
```

Nav index 3 = Misc, 4 = Configs, 5 = Settings — so both guards fire one page late.

**Observed** (`tools/probe_nav_revisit.py`, reproducible): visit Settings, navigate away, come
back — the Settings page is cleared and replaced with the Configs card. The Runtime status row,
Menu-key row and Log widget are gone for good. `_on_log` keeps working after the swap (verified),
so the loss is silent: log lines stop appearing in the menu.

**Side effect:** the preset listing rebuild and the model-list rescan both fire on the wrong page.

**Port decision:** implement the intended behaviour (rebuild on Configs, rescan on Misc) and
record it. Do not replicate the off-by-one.

### P2 · duplicate model copies between the root and `test/`

`test/` and `source/` both ship the same 5 model files (~78 MB duplicated). Harmless; the C++
port has a single `assets/models/`.

### P3 · absolute model path baked into a dev config

The dev `config.json` stores an absolute path, so a shipped copy of it breaks elsewhere. Already
noted in the Python bug audit; the C++ config loader should accept both relative and absolute and
normalise to relative when inside the app folder.

---

## Fixture format

Deliberately dumb so both languages can write/read it without dependencies:

```
<name>.json   { "name", "kind", "dtype", "shape"|"items", "tolerance", "note" }
<name>.bin    raw little-endian payload (floats as f32, decisions as u8)
```

`kind`: `f32[]` · `i32[]` · `bytes` · `decisions` (u8 codes with a sidecar legend) · `json`.

Generated only by `tools/oracle_dump.py` running against the pinned oracle commit.
