"""Measure the oracle's raw capture rate for the C2 gate comparison.

Same region size as the C++ live test so the numbers are comparable.

    py -3.10 tools/py_capture_bench.py
"""

import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "oracle" / "source"))

import main as m  # noqa: E402

BUDGET = 1.0
SIZES = {"bettercam": 240, "mss": 128}


def bench(backend: str, fov: int) -> None:
    cap = m.Capture(fov, backend)
    print(f"[{backend}] region {cap.get_region()} ", end="")
    if cap.backend != backend:
        print(f"(fell back to {cap.backend})", end="")
    frames = 0
    empty = 0
    t0 = time.perf_counter()
    while time.perf_counter() - t0 < BUDGET:
        frame = cap.capture()
        if frame is None:
            empty += 1
            continue
        frames += 1
    dt = time.perf_counter() - t0
    cap.close()
    print(f"-> {frames / dt:.1f} fps ({frames} frames, {empty} empty)")


for backend, size in SIZES.items():
    try:
        bench(backend, size)
    except Exception as exc:  # noqa: BLE001
        print(f"[{backend}] failed: {exc}")
