#!/usr/bin/env python3
"""Regenerate parity fixtures from the pinned Python oracle.

The oracle is the behavioural reference (docs/DECISIONS.md D1). This script is the ONLY
writer of tests/parity/fixtures/ - never hand-edit a fixture, change the oracle or extend
this script instead.

Usage:
    py -3.10 tools/oracle_dump.py                 # writes tests/parity/fixtures
    py -3.10 tools/oracle_dump.py --list          # show what would be written
    py -3.10 tools/oracle_dump.py --only aim      # one fixture

Fixture container (kept deliberately dumb so C++ needs no dependencies):
    <name>.json   { name, kind, dtype, shape|items, tolerance, note, oracle_commit }
    <name>.bin    raw little-endian payload
"""

from __future__ import annotations

import argparse
import json
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIXTURES = ROOT / "tests" / "parity" / "fixtures"
ORACLE = ROOT / "oracle"

# the dev tree is the fallback while the submodule is being set up
ORACLE_SRC = ORACLE / "source"
if not ORACLE_SRC.is_dir():
    ORACLE_SRC = Path(r"C:\Users\lnnr\Documents\clarity v3\source")
    if not ORACLE_SRC.is_dir():
        sys.exit("oracle not found - run: git submodule update --init oracle")


def oracle_commit() -> str:
    try:
        return subprocess.check_output(
            ["git", "-C", str(ORACLE), "rev-parse", "HEAD"],
            stderr=subprocess.DEVNULL, text=True).strip()
    except Exception:
        return "unknown"


COMMIT = oracle_commit()


def write_fixture(name: str, kind: str, payload: bytes, *, dtype: str = "f32",
                  shape: list[int] | None = None, items: list | None = None,
                  tolerance: float = 0.0, note: str = "") -> None:
    FIXTURES.mkdir(parents=True, exist_ok=True)
    header = {
        "name": name,
        "kind": kind,
        "dtype": dtype,
        "tolerance": tolerance,
        "note": note,
        "oracle_commit": COMMIT,
        "payload_bytes": len(payload),
    }
    if shape is not None:
        header["shape"] = shape
    if items is not None:
        header["items"] = items
    (FIXTURES / f"{name}.json").write_text(json.dumps(header, indent=2))
    (FIXTURES / f"{name}.bin").write_bytes(payload)
    print(f"  wrote {name}.json  ({kind}, {len(payload)} B)")


def f32(values) -> bytes:
    flat = [float(v) for v in values]
    return struct.pack(f"<{len(flat)}f", *flat)


def f64(values) -> bytes:
    """Preferred for values the oracle computed in double precision: storing f32 would
    quietly pre-round the expectation and hide small porting errors."""
    flat = [float(v) for v in values]
    return struct.pack(f"<{len(flat)}d", *flat)


# ---------------------------------------------------------------------------
# fixtures
# ---------------------------------------------------------------------------

def dump_config_defaults(m) -> None:
    """The full default schema, so the C++ port can prove field-for-field parity."""
    from dataclasses import asdict
    data = asdict(m.Config())
    payload = json.dumps(data, sort_keys=True, indent=2).encode()
    write_fixture("config_defaults", "json", payload,
                  note="asdict(Config()) - every field name and default must match")


def dump_config_coerce(tmp_config: Path, m) -> None:
    """Type coercion on load: strings->numbers, numbers->bool, junk ignored."""
    hostile = {
        "fov_size": "480",              # str -> int
        "confidence_threshold": "0.33",  # str -> float
        "aim_enabled": 1,                # int -> bool
        "smoothing": 12.7,               # float -> int (truncate)
        "model_path": "extra/x.onnx",
        "not_a_field": "ignored",
        "regular_strength": None,        # un-coercible -> keeps default
    }
    cm = m.ConfigManager(str(tmp_config))
    cm._apply(hostile)
    from dataclasses import asdict
    out = {"applied": asdict(cm.get()), "input": hostile}
    write_fixture("config_coerce", "json",
                  json.dumps(out, sort_keys=True, indent=2).encode(),
                  note="ConfigManager._apply coercion results for hostile input")


AIM_STEPS = 256


def dump_aim_response(m) -> None:
    """AimController.compute over a deterministic input sequence.

    Inputs are generated with a fixed seed and embedded in the fixture, so the C++
    side replays them rather than inventing its own. Exercises: deadzone both signs,
    micro-zone boundary, response curve, smoothing state carry-over.
    """
    rng = random.Random(0xC1A)
    params = m.Config()
    controller = m.AimController()

    rows = []
    for i in range(AIM_STEPS):
        # sweep the error outward then back, jittered - covers inside/outside deadzone,
        # below/above micro zone, and both signs, in one deterministic pass
        phase = (i / AIM_STEPS) * 6.283185307179586
        mag = 1.0 + (i % 97) * 1.7
        x_err = round(mag * (1.0 if i % 2 == 0 else -1.0) * abs(__import__("math").cos(phase)), 4)
        y_err = round(mag * 0.6 * abs(__import__("math").sin(phase)), 4)
        rows.append([x_err, y_err])

    inputs: list[float] = []
    outputs: list[float] = []
    for x_err, y_err in rows:
        dx, dy = controller.compute(
            target_x=240.0 + x_err, target_y=240.0 + y_err,
            center_x=240.0, center_y=240.0,
            strength=params.regular_strength,
            smoothing=params.smoothing / 100.0,
            deadzone_x=params.deadzone_x, deadzone_y=params.deadzone_y,
            micro_zone=params.micro_zone, micro_gain=params.micro_gain,
            response_curve=params.response_curve)
        inputs += [x_err, y_err]
        outputs += [dx, dy]

    write_fixture("aim_response_in", "f64[]", f64(inputs), shape=[len(rows), 2], dtype="f64",
                  note="x_err,y_err per step - replay these")
    write_fixture("aim_response_out", "f64[]", f64(outputs), shape=[len(rows), 2], dtype="f64",
                  tolerance=1e-9,
                  note="AimController.compute dx,dy - centre 240, strength/smoothing "
                       "from Config defaults; deadzone+micro+curve+smooth all exercised")


def dump_aim_reset(m) -> None:
    """reset() must return the filter to exactly zero - no residual movement."""
    c = m.AimController()
    c.compute(400.0, 100.0, 240.0, 240.0, 0.5, 0.5, 3.0, 3.0, 8.0, 0.25, 1.15)
    c.reset()
    dx, dy = c.compute(241.0, 241.0, 240.0, 240.0, 0.5, 0.5, 3.0, 3.0, 8.0, 0.25, 1.15)
    write_fixture("aim_reset", "f64[]", f64([dx, dy]), shape=[1, 2], dtype="f64", tolerance=1e-12,
                  note="one sample inside the deadzone after reset -> 0,0")


def dump_colour(m) -> None:
    """hex -> BGR. Junk falls back to the default (no exception)."""
    cases = ["#6B00E8", "6B00E8", "#FFFFFF", "#000000", "junk", "", None,
             "  #AABBCC  ", "#abc", "0x112233", "#GGGGGG", "ABCDEF"]
    out = [list(m._hex_to_bgr(c)) for c in cases]
    write_fixture("colour_bgr", "json",
                  json.dumps({"cases": [str(c) for c in cases], "expected": out},
                             indent=2).encode(),
                  note="_hex_to_bgr - invalid input yields the fallback tuple")


def dump_keycodes(m) -> None:
    """The key-name -> virtual-key table, and the mouse-button name set."""
    table = {str(k): int(v) for k, v in m._VK_KEY_NAMES.items()}
    cases = ["b", "B", "  B  ", "capslock", "caps lock", "CAPS", "shift", "lshift",
             "rshift", "ctrl", "alt", "f1", "f12", "0", "9", "space", "esc", "escape",
             "insert", "page up", "", "none", "unknownkey"]
    write_fixture("keycodes_vk", "json",
                  json.dumps({
                      "table": table,
                      "mouse_names": sorted(m._MOUSE_HOTKEY_NAMES),
                      "lookup_cases": cases,
                      "lookup_expected": [m._VK_KEY_NAMES.get(c.strip().lower()) for c in cases],
                  }, indent=2, sort_keys=True).encode(),
                  note="_VK_KEY_NAMES + the lower/strip normalisation key_held applies; "
                       "mouse_names is _MOUSE_HOTKEY_NAMES")


def dump_model_crypto(m) -> None:
    """AES-256-CBC + PKCS#7 round trip, plus the failure cases."""
    import os
    key = bytes.fromhex(m.AES_KEY_HEX)
    plaintext = b"ONNX-FIXTURE-" + bytes(range(256)) * 5
    iv = bytes((i * 3 + 1) & 0xFF for i in range(16))

    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    from cryptography.hazmat.primitives import padding as crypto_padding

    padder = crypto_padding.PKCS7(128).padder()
    padded = padder.update(plaintext) + padder.finalize()
    enc = Cipher(algorithms.AES(key), modes.CBC(iv)).encryptor()
    ciphertext = enc.update(padded) + enc.finalize()
    blob = iv + ciphertext

    write_fixture("model_crypto", "json",
                  json.dumps({
                      "key_hex": m.AES_KEY_HEX,
                      "iv_hex": iv.hex(),
                      "plaintext_hex": plaintext.hex(),
                      "plaintext_len": len(plaintext),
                      "blob_hex": blob.hex(),
                      # a corrupted last ciphertext block must break the padding
                      "bad_blob_hex": (iv + ciphertext[:-1] +
                                       bytes([ciphertext[-1] ^ 0xFF])).hex(),
                      "short_blob_hex": iv.hex(),
                  }, indent=2).encode(),
                  note="decrypt_model_file: [iv][ciphertext], PKCS7, errors on bad pad")


def _det(x1, y1, x2, y2, conf, cls=0):
    return [float(x1), float(y1), float(x2), float(y2), float(conf), int(cls)]


DET_CASES = {
    # overlapping cluster: the highest-score box must absorb the close ones
    "cluster": [_det(100, 100, 140, 200, 0.90), _det(103, 104, 143, 204, 0.85),
                _det(106, 108, 146, 208, 0.80), _det(300, 300, 340, 400, 0.70)],
    # disjoint boxes: all kept
    "disjoint": [_det(10, 10, 50, 90, 0.60), _det(100, 10, 140, 90, 0.55),
                 _det(200, 10, 240, 90, 0.95)],
    # identical scores: stable order must decide, not reordering
    "ties": [_det(0, 0, 40, 100, 0.5), _det(2, 0, 42, 100, 0.5),
             _det(200, 0, 240, 100, 0.5)],
    # confidence boundary: 0.45 filtered by >=, then > inside suppression
    "boundary": [_det(0, 0, 40, 100, 0.4499), _det(100, 0, 140, 100, 0.45),
                 _det(200, 0, 240, 100, 0.4501)],
    # zero-area and inverted boxes
    "degenerate": [_det(50, 50, 50, 50, 0.9), _det(60, 60, 40, 40, 0.8),
                   _det(100, 100, 140, 200, 0.7)],
}


def dump_postprocess(m) -> None:
    """Box suppression across the awkward cases, plus every dispatch shape."""
    import numpy as np
    results = {}
    for name, dets in DET_CASES.items():
        results[name] = [
            list(map(float, d)) for d in
            m.postprocess(np.array([dets], dtype=np.float32), 0.45, 0.5)
        ]

    # raw-YOLO layout [1, 4+nc, anchors]: channels are cx,cy,w,h,class scores
    raw = np.zeros((1, 5, 3), dtype=np.float32)
    raw[0, 0] = [100.0, 100.0, 300.0]      # cx
    raw[0, 1] = [100.0, 100.0, 300.0]      # cy
    raw[0, 2] = [20.0, 20.0, 20.0]         # w
    raw[0, 3] = [40.0, 40.0, 40.0]         # h
    raw[0, 4] = [0.9, 0.6, 0.8]            # class 0 score (first two overlap)
    raw_results = [list(map(float, d)) for d in m.postprocess(raw, 0.45, 0.5)]

    # multi-class argmax layout [1, 4+2, 2]
    raw_mc = np.zeros((1, 6, 2), dtype=np.float32)
    raw_mc[0, 0] = [50.0, 200.0]
    raw_mc[0, 1] = [50.0, 200.0]
    raw_mc[0, 2] = [10.0, 10.0]
    raw_mc[0, 3] = [20.0, 20.0]
    raw_mc[0, 4] = [0.3, 0.8]              # class 0
    raw_mc[0, 5] = [0.7, 0.2]              # class 1 -> argmax picks this one
    mc_results = [list(map(float, d)) for d in m.postprocess(raw_mc, 0.45, 0.5)]

    write_fixture("postprocess", "json", json.dumps({
        "native": results,
        "raw_yolo": raw_results,
        "raw_multiclass": mc_results,
        "conf": 0.45,
        "iou": 0.5,
        "max_det": 100,
        "dispatch": {
            "3d_6": "native", "3d_raw": "raw", "2d_6": "native", "2d_other": "none",
            "3d_3": "none",
        },
    }, indent=2, sort_keys=True).encode(),
        note="postprocess + NMS. `native` maps case -> kept boxes in order. "
             "Scores use >= for the mask and > inside suppression, as the oracle does.")


TRACK_STEPS = [
    # (detections, note) - a scripted story: lock, drift, distract, lose, reacquire
    ([_det(180, 100, 220, 300, 0.9)], "acquire"),
    ([_det(182, 102, 222, 302, 0.9)], "hold"),
    ([_det(184, 104, 224, 304, 0.9), _det(150, 100, 190, 300, 0.9)], "distract left"),
    ([_det(150, 100, 190, 300, 0.9)], "switch away"),
    ([], "lost"),
    ([], "still lost"),
    ([], "still lost"),
    ([], "still lost"),
    ([], "still lost"),
    ([], "still lost"),
    ([_det(190, 120, 230, 320, 0.8)], "reacquire after grace"),
    ([_det(150, 100, 190, 300, 0.95), _det(400, 100, 440, 300, 0.95)], "two equal"),
    ([_det(400, 100, 440, 300, 0.95)], "only far one"),
]


def dump_tracker(m) -> None:
    """Target stickiness over a scripted sequence."""
    for match_iou, ratio, grace, tag in ((0.30, 0.55, 5, "default"),
                                          (0.10, 0.90, 2, "eager")):
        tracker = m.TargetTracker(match_iou, ratio, grace)
        chosen = []
        switched = []
        for dets, _note in TRACK_STEPS:
            out = tracker.select([list(d) for d in dets], 200.0, 200.0)
            chosen.append(-1 if out is None else dets.index(out))
            switched.append(bool(tracker._switched))
        write_fixture(f"tracker_{tag}", "json", json.dumps({
            "match_iou": match_iou, "switch_ratio": ratio, "grace_frames": grace,
            "cx": 200.0, "cy": 200.0,
            "steps": TRACK_STEPS,
            "chosen": chosen,
            "switched": switched,
        }, indent=2).encode(),
            note="select() per step; chosen is the detection index or -1 for none")


AUTOFIRE_STEPS = [
    # now_s, on_target, enabled, held, auto_mode, note
    (0.00, True, False, True, False, "disabled"),
    (0.02, True, True, False, False, "not held"),
    (0.04, True, True, True, False, "arm (first on-target frame)"),
    (0.06, False, True, True, False, "slip off target"),
    (0.08, True, True, True, False, "rearm"),
    (0.10, True, True, True, False, "before settle"),
    (0.14, True, True, True, False, "settle reached -> fire"),
    (0.20, True, True, True, False, "semi: no second shot"),
    (0.30, True, True, True, True, "auto: pump"),
    (0.50, True, True, True, True, "auto: pump again"),
    (0.51, True, True, True, True, "too early for a pump"),
    (0.80, True, False, True, True, "disabled mid-stream"),
]


def dump_autofire(m) -> None:
    """Click state machine: settle delay, single-fire, auto pump, disarming.

    Triggerbot.update reads time.perf_counter() itself, so the clock is patched to the
    step's timestamp - otherwise the whole run happens within a few microseconds and the
    55 ms settle delay is never reached.
    """
    import time as _time

    t = m.Triggerbot()
    settle_s, pump_s = 0.055, 0.15
    fired = []

    class Rec:
        def click(self, button="left"):
            fired.append(True)

    state = {"now": 0.0}
    original = _time.perf_counter
    _time.perf_counter = lambda: state["now"]
    try:
        for now, on_target, enabled, held, auto_mode, _note in AUTOFIRE_STEPS:
            state["now"] = now
            before = len(fired)
            t.update(on_target, enabled, held, "auto" if auto_mode else "semi",
                     settle_s, pump_s, Rec())
            if len(fired) == before:
                fired.append(False)
    finally:
        _time.perf_counter = original

    write_fixture("autofire", "json", json.dumps({
        "settle_s": settle_s, "pump_s": pump_s,
        "steps": AUTOFIRE_STEPS,
        "fired": fired,
    }, indent=2).encode(),
        note="update() per step; fired is whether click() happened")


def dump_sendinput(m) -> None:
    """Exact INPUT structs the SendInput backend emits for a fixed call sequence.

    The backend calls ctypes.windll.user32.SendInput, so that attribute is replaced to
    capture the raw struct bytes instead of moving the real cursor.
    """
    import ctypes

    backend = m.SendInputBackend()
    calls: list[str] = []
    original = ctypes.windll.user32.SendInput

    def recorder(count, ptr, size):
        calls.append(ctypes.string_at(ptr, size).hex())
        return 1

    ctypes.windll.user32.SendInput = recorder
    try:
        for step in SENDINPUT_STEPS:
            kind, a, b = step
            if kind == "move":
                backend.move(a, b)
            else:
                backend.click(a)
    finally:
        ctypes.windll.user32.SendInput = original

    write_fixture("sendinput", "json", json.dumps({
        "sizeof_input": ctypes.sizeof(m.Input),
        "steps": SENDINPUT_STEPS,
        "calls_hex": calls,
        "fields": {
            "input_mouse": m.INPUT_MOUSE,
            "mouseeventf_move": m.MOUSEEVENTF_MOVE,
            "leftdown": m.MOUSEEVENTF_LEFTDOWN,
            "leftup": m.MOUSEEVENTF_LEFTUP,
            "rightdown": m.MOUSEEVENTF_RIGHTDOWN,
            "rightup": m.MOUSEEVENTF_RIGHTUP,
        },
    }, indent=2).encode(),
        note="one hex blob per SendInput call = the whole INPUT struct; the buffer's "
             "dx/dy persist across clicks by design")


SENDINPUT_STEPS = [
    ("move", 5, 3),
    ("move", 0, 0),        # no call at all
    ("move", -7, 2),
    ("click", "left", 0),
    ("click", "right", 0),
    ("click", "middle", 0),   # unknown -> no call
    ("move", 0, -1),
    ("click", "left", 0),
    ("click", "bogus", 0),    # unknown -> no call
    ("move", 12, 0),          # dx only
    ("move", 0, 0),           # no call
]


SERIAL_STEPS = [
    ("move", 4, 9),
    ("move", -300, 700),      # exercises the arduino int16 split, incl. negatives
    ("move", 0, 0),           # note: serial backends have NO zero guard - still writes
    ("click", "left", 0),
    ("click", "right", 0),    # ignored by every dialect (makcu always sends C 1)
    ("move", 1, -1),
]

SERIAL_CASES = ["makcu", "arduino", "rp2040"]


def dump_serial(m) -> None:
    """Wire bytes and log lines for the three MCU dialects.

    hardware-free: sys.modules["serial"].Serial is replaced with a recorder. Covers the
    readiness gate, reset, a failing write, and a port that will not open.
    """
    import sys
    import types

    class FakeSerial:
        def __init__(self, port, baudrate, timeout=None, write_timeout=None,
                     fail_write=False):
            self.is_open = True
            self.fail_write = fail_write
            self.writes = []
            self.closed = False

        def reset_input_buffer(self):
            pass

        def write(self, data):
            if self.fail_write:
                raise OSError("write timeout")
            self.writes.append(bytes(data).hex())
            return len(data)

        def close(self):
            self.is_open = False
            self.closed = True

    created: dict[str, FakeSerial] = {}

    def factory(fail_write):
        def make(port, baudrate, timeout=None, write_timeout=None):
            s = FakeSerial(port, baudrate, timeout, write_timeout, fail_write)
            created[port] = s
            return s
        return make

    fake = types.ModuleType("serial")
    fake.Serial = factory(False)
    had = "serial" in sys.modules
    original = sys.modules.get("serial")
    sys.modules["serial"] = fake

    cases = []
    try:
        for name in SERIAL_CASES:
            cls = {"makcu": m.MakcuBackend, "arduino": m.ArduinoBackend,
                   "rp2040": m.RP2040Backend}[name]
            logs: list[str] = []
            backend = cls("COM7")
            backend._log = None  # not used; logs captured via print
            import io
            import contextlib
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                for kind, a, b in SERIAL_STEPS:
                    if kind == "move":
                        backend.move(a, b)
                    else:
                        backend.click(a)
                avail_before_reset = backend.is_available()
                backend.reset()
                backend.move(5, 5)                 # after reset: unavailable -> silent
                avail_after_reset = backend.is_available()
            logs = [ln for ln in buf.getvalue().splitlines() if ln]
            cases.append({
                "backend": name,
                "steps": SERIAL_STEPS,
                "writes_hex": created["COM7"].writes,
                "logs": logs,
                "available_before_reset": avail_before_reset,
                "available_after_reset": avail_after_reset,
                "closed": created["COM7"].closed,
            })
            created.clear()

        # connect failure
        def boom(port, baudrate, timeout=None, write_timeout=None):
            raise OSError("access denied")
        fake.Serial = boom
        import io
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            broken = m.MakcuBackend("COM99")
            broken_available = broken.is_available()
            broken.move(1, 2)                      # unavailable -> silent, no writes
            broken.reset()
        connect_failure = {
            "logs": [ln for ln in buf.getvalue().splitlines() if ln],
            "available": broken_available,
        }

        # failing write
        fake.Serial = factory(True)
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            failing = m.ArduinoBackend("COM8")
            failing.move(3, 4)
            failing.click("left")
        write_failure = {"logs": [ln for ln in buf.getvalue().splitlines() if ln]}
    finally:
        if had:
            sys.modules["serial"] = original
        else:
            sys.modules.pop("serial", None)

    write_fixture("serial", "json", json.dumps({
        "steps": SERIAL_STEPS,
        "cases": cases,
        "connect_failure": connect_failure,
        "write_failure": write_failure,
        "baudrate": 115200,
    }, indent=2).encode(),
        note="wire bytes per dialect; serial has no zero guard and arduino/RP2040 clicks "
             "are no-ops")


VPAD_STEPS = [
    ("move", 5, 3),
    ("move", 50, 0),
    ("move", 200, -200),      # both beyond max_delta -> clamped to +-1
    ("move", 0, 0),           # no zero guard: still sends
    ("move", -1, -1),
    ("move", 100, -100),      # exactly max_delta at sens 1.0 -> +-1.0
]

VPAD_SENSITIVITIES = [1.0, 2.0, 0.01]   # 0.01 is below the 0.05 floor


def dump_udp_vpad(m) -> None:
    """Datagrams and log lines for the virtual-pad backend, across sensitivities.

    Patches socket.socket so nothing leaves the machine.
    """
    import socket as socket_mod

    class FakeSocket:
        def __init__(self, *args):
            self.sent = []
            self.closed = False

        def sendto(self, data, addr):
            self.sent.append({"hex": bytes(data).hex(), "addr": list(addr)})
            return len(data)

        def close(self):
            self.closed = True

    created = []

    def factory(*args, **kwargs):
        s = FakeSocket(*args)
        created.append(s)
        return s

    original = socket_mod.socket
    socket_mod.socket = factory
    cases = []
    try:
        for sens in VPAD_SENSITIVITIES:
            cfg = m.ConfigManager("no-such-config-vpad.json")
            cfg.get().ds4_sensitivity = sens

            logs: list[str] = []
            import io
            import contextlib
            buf = io.StringIO()
            backend = m.DS4RewasdBackend("127.0.0.1", 12345)
            backend._cfg = cfg
            with contextlib.redirect_stdout(buf):
                for kind, a, b in VPAD_STEPS:
                    backend.move(a, b)
                backend.click("left")          # no-op, must not send
                avail_before = backend.is_available()
                backend.reset()                # zero packet, then close
                avail_after = backend.is_available()
                backend.move(9, 9)             # after reset: silent
            logs = [ln for ln in buf.getvalue().splitlines() if ln]
            cases.append({
                "sensitivity": sens,
                "steps": VPAD_STEPS,
                "sent": created[-1].sent,
                "logs": logs,
                "available_before_reset": avail_before,
                "available_after_reset": avail_after,
                "closed": created[-1].closed,
            })

        # socket creation failure
        def boom(*args, **kwargs):
            raise OSError("no sockets")
        socket_mod.socket = boom
        import io
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            broken = m.DS4RewasdBackend("127.0.0.1", 12345)
            broken_available = broken.is_available()
            broken.move(1, 2)
            broken.reset()
        connect_failure = {
            "logs": [ln for ln in buf.getvalue().splitlines() if ln],
            "available": broken_available,
        }
    finally:
        socket_mod.socket = original

    write_fixture("udp_vpad", "json", json.dumps({
        "ip": "127.0.0.1",
        "port": 12345,
        "cases": cases,
        "connect_failure": connect_failure,
    }, indent=2).encode(),
        note="datagrams are '<sx:.4f>,<sy:.4f>,0.0'; reset sends its zero packet then "
             "closes; there is no zero-delta guard")


def dump_usb_vidpid(m) -> None:
    """stable_vidpid is deterministic per node, so it can be pinned for fixed nodes.

    uuid.getnode() is patched so the oracle function itself produces each sample.
    """
    import sys
    import uuid

    nodes = [0, 1, 0x001122334455, 0xFFFFFFFFFFFF, 0xAABBCCDDEEFF]
    original = uuid.getnode
    expected = []
    try:
        for n in nodes:
            uuid.getnode = lambda n=n: n
            expected.append(list(m._ca_stable_vidpid()))
    finally:
        uuid.getnode = original

    write_fixture("usb_vidpid", "json", json.dumps({
        "nodes": [f"{n:012x}" for n in nodes],
        "expected": expected,
        "vids": [0x046D, 0x1532, 0x1B1C, 0x045E, 0x093A, 0x30FA, 0x248A,
                 0x04F2, 0x0C45, 0x1BCF, 0x25A7, 0x3938, 0x0461],
    }, indent=2).encode(),
        note="same MT19937 seeding and draws as python random.Random(node ^ 0xA5A5A5A5)")

    # raw state probe: first draws from the same seeds, so the seeding itself can be
    # checked independently of choice()/randint()
    import random as _random
    probes = {}
    for n in nodes:
        seed = (int(n) ^ 0xA5A5A5A5) & 0xFFFFFFFFFFFF
        r = _random.Random(seed)
        probes[f"{seed:012x}"] = [r.getrandbits(32) for _ in range(6)]
    write_fixture("usb_rng", "json",
                  json.dumps({"probes": probes}, indent=2, sort_keys=True).encode(),
                  note="first six genrand_uint32 outputs per seed")


def dump_usb_hid(m) -> None:
    """Init sequence, emit clamping and teardown order for the virtual-USB backend.

    No driver needed: ctypes.WinDLL and _ca_find_dll are replaced. Passthrough threads are
    stubbed out (relay + pump need a live device and are smoke-tested separately), so the
    recorded sequence is deterministic.
    """
    import ctypes

    calls: list = []

    class _Fn:
        def __init__(self, handler):
            self.handler = handler
            self.argtypes = None
            self.restype = None

        def __call__(self, *args):
            return self.handler(*args)

    class FakeDll:
        def __init__(self):
            self.server_calls = 0
            # expose the handlers as attribute-assignable callables like ctypes exports
            for _name in ("NewUSBServer", "CloseUSBServer", "CreateUSBBus", "RemoveUSBBus",
                          "CreateMouseDevice", "SetMouseDeviceState", "RemoveMouseDevice"):
                setattr(self, _name, _Fn(getattr(self, _name)))

        def NewUSBServer(self, cfg_ptr, out_ptr, ctx):
            self.server_calls += 1
            c = getattr(cfg_ptr, "_obj", cfg_ptr)
            calls.append({
                "op": "NewUSBServer",
                "addr": (c.addr or b"").decode() if c.addr is not None else None,
                "connection_timeout_ms": c.connection_timeout_ms,
                "device_handler_connect_timeout_ms": c.device_handler_connect_timeout_ms,
                "write_batch_flush_interval_ms": c.write_batch_flush_interval_ms,
                "attempt": self.server_calls,
            })
            if self.server_calls == 1:
                return 0           # first port busy -> forces the retry branch
            getattr(out_ptr, "_obj", out_ptr).value = 0x1000
            return 1

        def CloseUSBServer(self, server):
            calls.append({"op": "CloseUSBServer", "server": server})
            return 1

        def CreateUSBBus(self, server, out_ptr):
            calls.append({"op": "CreateUSBBus", "server": server})
            getattr(out_ptr, "_obj", out_ptr).value = 0x2000
            return 1

        def RemoveUSBBus(self, server, bus):
            calls.append({"op": "RemoveUSBBus", "server": server, "bus": bus})
            return 1

        def CreateMouseDevice(self, server, out_ptr, bus, port, vid, pid):
            calls.append({"op": "CreateMouseDevice", "server": server, "bus": bus,
                          "port": port, "vid": vid, "pid": pid})
            getattr(out_ptr, "_obj", out_ptr).value = 0x3000
            return 1

        def SetMouseDeviceState(self, dev, state):
            calls.append({"op": "SetMouseDeviceState", "dev": dev,
                          "buttons": state.Buttons, "dx": state.DX, "dy": state.DY,
                          "wheel": state.Wheel, "pan": state.Pan})
            return 1

        def RemoveMouseDevice(self, dev):
            calls.append({"op": "RemoveMouseDevice", "dev": dev})
            return 1

    fake = FakeDll()
    logs: list[str] = []

    original_dll = ctypes.WinDLL
    original_find = m._ca_find_dll
    original_sleep = m.time.sleep
    original_sp = m.ClarityAimBackend._start_passthrough

    import uuid

    pinned_node = 0xAABBCCDDEEFF
    original_node = uuid.getnode
    uuid.getnode = lambda: pinned_node
    ctypes.WinDLL = lambda path: fake
    m._ca_find_dll = lambda name: "C:\\fake\\hc.dll"
    m.time.sleep = lambda s: logs.append(f"sleep {s}")
    m.ClarityAimBackend._start_passthrough = lambda self: logs.append("passthrough-stub")

    backend = None
    try:
        backend = m.ClarityAimBackend({"ds4_sensitivity": 1.0}, log=logs.append)
        # emit clamps: dx/dy/wheel to +-32767, buttons masked to a byte
        backend._emit(5, -6, 0x1FF, 0)
        backend._emit(40000, -40000, 0x01, 40000)
        backend._emit(0, 0, 0x02, -40000)
        backend.reset()
    finally:
        ctypes.WinDLL = original_dll
        m._ca_find_dll = original_find
        uuid.getnode = original_node
        m.time.sleep = original_sleep
        m.ClarityAimBackend._start_passthrough = original_sp

    write_fixture("usb_hid", "json", json.dumps({
        "node": f"{pinned_node:012x}",
        "calls": calls,
        "logs": logs,
        "button_lookup": {b: m._CA_BTN.get(b, 0x01)
                          for b in ["left", "right", "middle", "back", "forward", "bogus"]},
        "state_size": ctypes.sizeof(m._CAMouseState),
        "state_dx_offset": m._CAMouseState.DX.offset,
        "available_after_reset": backend.is_available() if backend else None,
    }, indent=2).encode(),
        note="fake DLL; the first NewUSBServer fails to force the 3241->3243 retry. Emit "
             "clamps and the teardown order are the parity surface.")

def dump_preprocess(m) -> None:
    """Preprocess tensors for fixed frames: the fast path and the letterbox path.

    Inference.preprocess only touches _img_buf/model_w/model_h, so a spy object stands in
    for a loaded session - no model, no GPU.
    """
    import numpy as np

    class Spy:
        def __init__(self, model_w, model_h):
            self.model_w = model_w
            self.model_h = model_h
            self._img_buf = np.empty((1, 3, model_h, model_w), np.float32)

    rng = np.random.default_rng(0xC1A3)
    cases = []

    # 12 fast-path frames (frame size == model size) and 8 letterbox frames
    for i in range(20):
        fast = i < 12
        if fast:
            w = h = 8
        else:
            w, h = 10, 6
        frame = rng.integers(0, 256, size=(h, w, 4), dtype=np.uint8)
        spy = Spy(8, 8)
        out = m.Inference.preprocess(spy, frame).copy()
        cases.append({
            "mode": "fast" if fast else "letterbox",
            "width": w,
            "height": h,
            "bgra_hex": frame.tobytes().hex(),
            "expected_hex": out.astype(np.float32).tobytes().hex(),
        })

    write_fixture("preprocess", "json", json.dumps({
        "model_w": 8,
        "model_h": 8,
        "pad": int(m.Inference and 114),
        "cases": cases,
    }, indent=2).encode(),
        note="planar RGB float32 /255; fast frames are 8x8, letterbox frames 10x6")


def dump_adapter_pick(m) -> None:
    """Adapter enumeration is machine-dependent, so record it rather than assert values."""
    idx, name = m._pick_dml_adapter()
    write_fixture("adapter_pick", "json", json.dumps({
        "index": int(idx),
        "name": name,
        "note": "this machine only; the C++ side asserts the same call is sane",
    }, indent=2).encode(),
        note="DXGI adapter pick for DirectML")


def dump_hwid(m) -> None:
    """Machine fingerprint. The raw parts come from `wmic`, which the C++ port replaces
    with native reads, so both the inputs and the resulting hash are recorded: the hash
    step is machine-independent, the inputs are machine-specific."""
    import hashlib
    try:
        serial = subprocess.check_output(["wmic", "baseboard", "get", "serialnumber"],
                                         shell=True).decode().split("\n")[1].strip()
        cpu = subprocess.check_output(["wmic", "cpu", "get", "processorid"],
                                      shell=True).decode().split("\n")[1].strip()
    except Exception as e:
        serial, cpu = f"<error: {e}>", ""
    raw = f"{serial}-{cpu}-CLARITY-V3"
    write_fixture("hwid", "json",
                  json.dumps({
                      "baseboard_serial": serial,
                      "processor_id": cpu,
                      "raw": raw,
                      "suffix": "-CLARITY-V3",
                      "hash": hashlib.sha256(raw.encode()).hexdigest().upper(),
                      "oracle_get_hwid": m.get_hwid(),
                  }, indent=2).encode(),
                  note="sha256(raw).upper(); raw = '<baseboard>-<processorid>-CLARITY-V3'")


# ---------------------------------------------------------------------------

DUMPERS = {
    "config": lambda m, tmp: (dump_config_defaults(m), dump_config_coerce(tmp, m)),
    "aim": lambda m, tmp: (dump_aim_response(m), dump_aim_reset(m)),
    "colour": lambda m, tmp: dump_colour(m),
    "keycodes": lambda m, tmp: dump_keycodes(m),
    "hwid": lambda m, tmp: dump_hwid(m),
    "model_crypto": lambda m, tmp: dump_model_crypto(m),
    "postprocess": lambda m, tmp: dump_postprocess(m),
    "tracker": lambda m, tmp: dump_tracker(m),
    "autofire": lambda m, tmp: dump_autofire(m),
    "sendinput": lambda m, tmp: dump_sendinput(m),
    "serial": lambda m, tmp: dump_serial(m),
    "udp_vpad": lambda m, tmp: dump_udp_vpad(m),
    "usb_hid": lambda m, tmp: dump_usb_hid(m),
    "usb_vidpid": lambda m, tmp: dump_usb_vidpid(m),
    "preprocess": lambda m, tmp: dump_preprocess(m),
    "adapter_pick": lambda m, tmp: dump_adapter_pick(m),
}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", choices=[*DUMPERS, "all"], default="all")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()

    if args.list:
        print("fixtures:")
        for k in DUMPERS:
            print(f"  {k}")
        print(f"target: {FIXTURES}")
        print(f"oracle: {ORACLE_SRC}  @ {COMMIT[:12]}")
        return 0

    # the oracle's ConfigManager writes config.json next to the source, so run there
    sys.path.insert(0, str(ORACLE_SRC))

    before = set(os.listdir(ORACLE_SRC))
    os.chdir(ORACLE_SRC)
    import main as m  # noqa: E402
    os.chdir(ROOT)

    # a throwaway path so the coercion fixture never touches the oracle's config.json
    tmp_config = FIXTURES / "_tmp_config.json"

    names = list(DUMPERS) if args.only == "all" else [args.only]
    print(f"oracle @ {COMMIT[:12]}  ->  {FIXTURES}")
    for n in names:
        print(f"[{n}]")
        DUMPERS[n](m, tmp_config)

    if tmp_config.exists():
        tmp_config.unlink()
    _ = before
    print("done.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
