#!/usr/bin/env python3
"""Validation for the Tier 1/2 optimization pass on source/main.py.

Run with the build interpreter:  py -3.10 validate_tier12.py
Checks:
  1. main.py compiles and imports cleanly
  2. DXGI adapter pick returns a sane device
  3. preprocess fast path == old resize/letterbox/normalize chain (same size)
  4. new cv2 NMS == old pure-Python NMS (same kept boxes, same order policy)
  5. postprocess native + raw-yolo smoke tests
  6. CaptureWorker publishes and wait_frame blocks/notifies correctly
  7. key_held / mouse_held return plain bools without the keyboard lib path
"""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "source"))
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "source"))  # config.json lives here

import numpy as np
import cv2

import main as m

ok = True


def check(name, cond, extra=""):
    global ok
    print(f"[{'PASS' if cond else 'FAIL'}] {name}" + (f"  {extra}" if extra else ""))
    if not cond:
        ok = False


# --- 1. module imported -----------------------------------------------------
check("module import", m is not None)

# --- 2. DXGI adapter pick ---------------------------------------------------
idx, name = m._pick_dml_adapter()
check("DXGI adapter pick", isinstance(idx, int) and idx >= 0, f"-> #{idx} {name}")

# --- 3. preprocess fast path equivalence ------------------------------------
inf = m.Inference.__new__(m.Inference)          # no model load
inf.model_h = inf.model_w = 480
inf._img_buf = np.empty((1, 3, 480, 480), dtype=np.float32)

frame = np.random.randint(0, 255, (480, 480, 3), dtype=np.uint8)
fast = inf.preprocess(frame).copy()

# old chain (same-size case: scale == 1 -> resize/border are no-ops)
rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
ref = (rgb.astype(np.float32) / 255.0).transpose(2, 0, 1)[np.newaxis, ...]
check("preprocess fast path == old chain", np.allclose(fast, ref, atol=1e-6),
      f"maxdiff={np.abs(fast - ref).max():.2e}")

# general path still works on odd sizes
inf2 = m.Inference.__new__(m.Inference)
inf2.model_h = inf2.model_w = 480
inf2._img_buf = np.empty((1, 3, 480, 480), dtype=np.float32)
odd = np.random.randint(0, 255, (320, 320, 3), dtype=np.uint8)
out2 = inf2.preprocess(odd)
check("preprocess letterbox path", out2.shape == (1, 3, 480, 480))

# --- 4. NMS equivalence -----------------------------------------------------
def old_nms(dets, iou_thresh):
    def iou(a, b):
        ix1, iy1 = max(a[0], b[0]), max(a[1], b[1])
        ix2, iy2 = min(a[2], b[2]), min(a[3], b[3])
        iw, ih = max(0.0, ix2 - ix1), max(0.0, iy2 - iy1)
        inter = iw * ih
        ua = (a[2]-a[0])*(a[3]-a[1]) + (b[2]-b[0])*(b[3]-b[1]) - inter
        return inter / ua if ua > 0 else 0.0
    keep = []
    while dets:
        best = dets[0]
        keep.append(best)
        dets = [d for d in dets[1:] if iou(best[:4], d[:4]) < iou_thresh]
    return keep

rng = np.random.default_rng(7)
for trial in range(20):
    n = int(rng.integers(1, 40))
    xy = rng.uniform(0, 380, (n, 2))
    wh = rng.uniform(10, 100, (n, 2))
    conf = rng.uniform(0.4, 0.99, n)
    cls = np.zeros(n)
    dets_np = np.column_stack([xy, xy + wh, conf, cls]).astype(np.float32)

    old_in = [[float(d[0]), float(d[1]), float(d[2]), float(d[3]), float(d[4]), int(d[5])]
              for d in dets_np]
    old_in.sort(key=lambda x: x[4], reverse=True)
    old_keep = old_nms(old_in, 0.45)

    new_keep = m._nms_cv2(dets_np, 0.45, 0.40)

    old_set = {(round(d[0], 3), round(d[1], 3), round(d[2], 3), round(d[3], 3)) for d in old_keep}
    new_set = {(round(d[0], 3), round(d[1], 3), round(d[2], 3), round(d[3], 3)) for d in new_keep}
    if old_set != new_set:
        check(f"NMS equivalence trial {trial}", False, f"old={len(old_set)} new={len(new_set)}")
        break
    # order policy: confidence-descending preserved
    confs = [d[4] for d in new_keep]
    if confs != sorted(confs, reverse=True):
        check(f"NMS order trial {trial}", False)
        break
else:
    check("NMS equivalence (20 random scenes)", True)

# --- 5. postprocess smoke ----------------------------------------------------
native = np.zeros((1, 5, 6), dtype=np.float32)
native[0, 0] = [10, 10, 60, 60, 0.9, 0]
native[0, 1] = [12, 12, 62, 62, 0.8, 0]      # duplicate of 0 -> suppressed
native[0, 2] = [200, 200, 260, 260, 0.7, 0]
native[0, 3] = [300, 300, 350, 350, 0.2, 0]  # below conf -> dropped
r = m.postprocess(native, 0.4, 0.45)
check("postprocess native", len(r) == 2 and abs(r[0][4] - 0.9) < 1e-6, f"-> {len(r)} dets")

raw = np.zeros((1, 5, 10), dtype=np.float32)  # [1, 4+nc, anchors], 1 class
raw[0, :, 0] = [35, 35, 50, 50, 0.9]          # xywh + conf
raw[0, :, 1] = [37, 37, 50, 50, 0.8]
raw[0, :, 2] = [230, 230, 60, 60, 0.7]
r2 = m.postprocess(raw, 0.4, 0.45)
check("postprocess raw-yolo", len(r2) == 2, f"-> {len(r2)} dets")

# --- 6. CaptureWorker ---------------------------------------------------------
class FakeCfg:
    class C:
        fov_size = 64
        capture_fps = 500
    def get(self):
        return self.C()

class FakeCapture:
    def __init__(self):
        self.calls = 0
    def update_fov(self, size):
        pass
    def capture(self):
        self.calls += 1
        return np.zeros((64, 64, 3), dtype=np.uint8)

fc = FakeCapture()
w = m.CaptureWorker(fc, FakeCfg())
w.start()
seq, frame = w.wait_frame(0, timeout=2.0)
check("CaptureWorker publishes", seq >= 1 and frame is not None, f"seq={seq}")
t0 = time.perf_counter()
seq2, _ = w.wait_frame(seq, timeout=2.0)
dt = time.perf_counter() - t0
check("CaptureWorker new-frame wait", seq2 > seq and dt < 1.0, f"dt={dt*1000:.0f}ms")
w.stop()
w.join(timeout=1.0)
check("CaptureWorker stops cleanly", not w.is_alive())
# with the worker stopped, no new frame ever arrives -> wait times out
t0 = time.perf_counter()
seq3, _ = w.wait_frame(seq2, timeout=0.3)
dt = time.perf_counter() - t0
check("CaptureWorker timeout path", seq3 == seq2 and 0.25 < dt < 0.6, f"dt={dt*1000:.0f}ms")

# --- 7. hotkeys ----------------------------------------------------------------
kh = m.key_held("g")
mh = m.mouse_held("right")
check("key_held bool", isinstance(kh, bool))
check("mouse_held bool", isinstance(mh, bool))
check("VK map covers common keys", all(k in m._VK_KEY_NAMES for k in
      ("g", "capslock", "shift", "f1", "5", "space")))

print()
print("ALL PASS" if ok else "SOME FAILURES")
sys.exit(0 if ok else 1)
