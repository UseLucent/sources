"""Detection-rate comparison for the C3 gate — pipeline only (no capture pacing).

Grabs a fixed pool of frames once, then loops prepare+inference+postprocess over them. Capture
is refresh-bound at ~60 Hz, so including it would hide the pipeline behind the monitor.

    py -3.10 tools/py_detect_bench.py
"""

import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "oracle" / "source"))

import main as m  # noqa: E402

MODEL = ROOT / "assets" / "models" / "fortnite-best.onnx"
BUDGET = 3.0
POOL = 24


def main() -> int:
    if not MODEL.exists():
        print(f"missing model: {MODEL}")
        return 1

    inference = m.Inference(str(MODEL), 320)
    cam = m.Capture(inference.model_w, "bettercam")

    frames = []
    while len(frames) < POOL:
        frame = cam.capture()
        if frame is not None:
            frames.append(frame)
    cam.close()
    print(f"python: pool of {len(frames)} frames, provider "
          f"{inference.session.get_providers()[0]}")

    runs = 0
    detections = 0
    t0 = time.perf_counter()
    i = 0
    while time.perf_counter() - t0 < BUDGET:
        out = inference.run(frames[i % len(frames)])
        detections += len(m.postprocess(out, 0.40, 0.45))
        i += 1
        runs += 1

    dt = time.perf_counter() - t0
    print(f"python: {runs / dt:.1f} fps pipeline, {detections} detections, "
          f"{inference.model_w}x{inference.model_h}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
