# Clarity V3 - Monolithic runtime
# Compile with: py -3.10 -m nuitka --module main.py --output-dir=.. --mingw64

import os
import sys
import json
import time
import math
import hashlib
import subprocess
import threading
import ctypes
import socket
import urllib.request
from abc import ABC, abstractmethod
from dataclasses import dataclass, asdict
from typing import Optional, Tuple, List

# -----------------------------------------------------------------------------
# CONFIGURATION
# -----------------------------------------------------------------------------

@dataclass
class Config:
    fov_size: int = 480
    capture_fps: int = 144
    capture_backend: str = "mss"
    model_path: str = "extra/fortnite.onnx"
    confidence_threshold: float = 0.40
    nms_threshold: float = 0.45
    inference_device: str = "auto"
    aim_enabled: bool = True
    aim_hotkey: str = "capslock"
    aim_bone: str = "head"
    custom_offset: float = 0.10
    regular_fov: float = 160
    ads_fov: float = 80
    regular_strength: float = 0.50
    ads_strength: float = 0.70
    smoothing: int = 50
    deadzone_x: float = 3.0
    deadzone_y: float = 3.0
    micro_zone: float = 8.0
    micro_gain: float = 0.25
    response_curve: float = 1.15
    trigger_enabled: bool = False
    trigger_hotkey: str = "shift"
    trigger_mode: str = "semi"
    trigger_settle_ms: float = 55.0
    trigger_pump_ms: float = 150.0
    input_backend: str = "sendinput"
    ds4_rewasd_ip: str = "127.0.0.1"
    ds4_rewasd_port: int = 12345
    makcu_port: str = "COM3"
    arduino_port: str = "COM3"
    rp2040_port: str = "COM3"
    overlay_enabled: bool = True
    draw_fov: bool = True
    draw_boxes: bool = True
    draw_tracers: bool = False
    keyauth_url: str = ""
    keyauth_appname: str = ""
    keyauth_ownerid: str = ""


class ConfigManager:
    def __init__(self, path: str = "config.json"):
        self.path = path
        self._lock = threading.Lock()
        self._config = Config()
        self._load()

    def _load(self):
        if os.path.exists(self.path):
            try:
                with open(self.path, "r") as f:
                    data = json.load(f)
                self._apply(data)
            except Exception as e:
                print(f"[Config] Failed to load {self.path}: {e}")

    def _apply(self, data: dict):
        with self._lock:
            for key, value in data.items():
                if hasattr(self._config, key):
                    expected_type = type(getattr(self._config, key))
                    try:
                        if expected_type == bool:
                            setattr(self._config, key, bool(value))
                        elif expected_type == int:
                            setattr(self._config, key, int(value))
                        elif expected_type == float:
                            setattr(self._config, key, float(value))
                        else:
                            setattr(self._config, key, value)
                    except Exception as e:
                        print(f"[Config] Bad value for {key}: {e}")

    def save(self):
        with self._lock:
            with open(self.path, "w") as f:
                json.dump(asdict(self._config), f, indent=2)

    def update(self, **kwargs):
        self._apply(kwargs)
        self.save()

    def get(self) -> Config:
        with self._lock:
            return self._config

    def reload(self):
        self._load()


cfg = ConfigManager()

# -----------------------------------------------------------------------------
# CRYPTO
# -----------------------------------------------------------------------------

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives import padding as crypto_padding
from cryptography.hazmat.backends import default_backend

# Matches Clarity V2.2 model encryption key
AES_KEY_HEX = "37f730f86676988b92a2354a975b45e6d1f9ac143305b3dc384635f9f0b2c000"


def decrypt_model_file(path: str) -> bytes:
    """Decrypt a Clarity V2.2 encrypted ONNX model file in memory."""
    key = bytes.fromhex(AES_KEY_HEX)
    if len(key) != 32:
        raise ValueError("Key must be 32 bytes for AES-256")

    with open(path, "rb") as f:
        data = f.read()

    iv = data[:16]
    encrypted = data[16:]

    cipher = Cipher(algorithms.AES(key), modes.CBC(iv), backend=default_backend())
    decryptor = cipher.decryptor()
    padded = decryptor.update(encrypted) + decryptor.finalize()

    unpadder = crypto_padding.PKCS7(128).unpadder()
    return unpadder.update(padded) + unpadder.finalize()

# -----------------------------------------------------------------------------
# AUTH / HWID
# -----------------------------------------------------------------------------

def get_hwid() -> str:
    try:
        serial = subprocess.check_output("wmic baseboard get serialnumber", shell=True).decode().split("\n")[1].strip()
        cpu = subprocess.check_output("wmic cpu get processorid", shell=True).decode().split("\n")[1].strip()
        raw = f"{serial}-{cpu}-CLARITY-V3"
        return hashlib.sha256(raw.encode()).hexdigest().upper()
    except Exception:
        return "UNKNOWN-HWID"


class AuthClient:
    def __init__(self, app_name: str, owner_id: str, secret: str, version: str = "1.0"):
        self.app_name = app_name
        self.owner_id = owner_id
        self.secret = secret
        self.version = version
        self.hwid = get_hwid()

    def login(self, key: str) -> bool:
        # TODO: integrate real KeyAuth SDK
        print(f"[Auth] Validating key '{key}' with HWID {self.hwid[:16]}...")
        return True

    def heartbeat(self) -> bool:
        return True

# -----------------------------------------------------------------------------
# INPUT BACKENDS
# -----------------------------------------------------------------------------

class InputBackend(ABC):
    @abstractmethod
    def move(self, dx: int, dy: int) -> None:
        pass

    @abstractmethod
    def click(self, button: str = "left") -> None:
        pass

    @abstractmethod
    def reset(self) -> None:
        pass

    @abstractmethod
    def is_available(self) -> bool:
        pass


# Windows SendInput
INPUT_MOUSE = 0
MOUSEEVENTF_MOVE = 0x0001
MOUSEEVENTF_LEFTDOWN = 0x0002
MOUSEEVENTF_LEFTUP = 0x0004
MOUSEEVENTF_RIGHTDOWN = 0x0008
MOUSEEVENTF_RIGHTUP = 0x0010


class MouseInput(ctypes.Structure):
    _fields_ = [
        ("dx", ctypes.c_long),
        ("dy", ctypes.c_long),
        ("mouseData", ctypes.c_ulong),
        ("dwFlags", ctypes.c_ulong),
        ("time", ctypes.c_ulong),
        ("dwExtraInfo", ctypes.POINTER(ctypes.c_ulong)),
    ]


class Input_I(ctypes.Union):
    _fields_ = [("mi", MouseInput), ("ki", ctypes.c_ubyte * 28)]


class Input(ctypes.Structure):
    _fields_ = [("type", ctypes.c_ulong), ("ii", Input_I)]


class SendInputBackend(InputBackend):
    def __init__(self):
        self._buf = Input(type=INPUT_MOUSE, ii=Input_I(mi=MouseInput(
            dx=0, dy=0, mouseData=0, dwFlags=MOUSEEVENTF_MOVE, time=0, dwExtraInfo=None)))
        self._size = ctypes.sizeof(Input)

    def move(self, dx: int, dy: int) -> None:
        if dx == 0 and dy == 0:
            return
        self._buf.ii.mi.dx = int(dx)
        self._buf.ii.mi.dy = int(dy)
        self._buf.ii.mi.dwFlags = MOUSEEVENTF_MOVE
        ctypes.windll.user32.SendInput(1, ctypes.byref(self._buf), self._size)

    def click(self, button: str = "left") -> None:
        if button == "left":
            down, up = MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP
        elif button == "right":
            down, up = MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP
        else:
            return
        self._buf.ii.mi.dwFlags = down
        ctypes.windll.user32.SendInput(1, ctypes.byref(self._buf), self._size)
        self._buf.ii.mi.dwFlags = up
        ctypes.windll.user32.SendInput(1, ctypes.byref(self._buf), self._size)

    def reset(self) -> None:
        pass

    def is_available(self) -> bool:
        return True


class DS4RewasdBackend(InputBackend):
    def __init__(self, ip: str = "127.0.0.1", port: int = 12345):
        self.ip = ip
        self.port = port
        self.addr = (ip, port)
        self._sock = None
        self._connect()

    def _connect(self):
        try:
            self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        except Exception as e:
            print(f"[DS4Rewasd] Failed to create socket: {e}")

    def move(self, dx: int, dy: int) -> None:
        if self._sock is None:
            return
        max_delta = 100.0
        sx = max(-1.0, min(1.0, dx / max_delta))
        sy = max(-1.0, min(1.0, dy / max_delta))
        msg = f"{sx:.4f},{sy:.4f},0.0".encode("utf-8")
        try:
            self._sock.sendto(msg, self.addr)
        except Exception as e:
            print(f"[DS4Rewasd] Send error: {e}")

    def click(self, button: str = "left") -> None:
        pass

    def reset(self) -> None:
        if self._sock is not None:
            try:
                self._sock.sendto(b"0.0000,0.0000,0.0000", self.addr)
            except Exception:
                pass
            self._sock.close()
            self._sock = None

    def is_available(self) -> bool:
        return self._sock is not None


class SerialBackend(InputBackend):
    def __init__(self, port: str, baudrate: int = 115200):
        self.port = port
        self.baudrate = baudrate
        self._ser = None
        self._connect()

    def _connect(self):
        try:
            import serial
            self._ser = serial.Serial(self.port, self.baudrate, timeout=0.001, write_timeout=0.001)
            self._ser.reset_input_buffer()
            time.sleep(0.1)
        except Exception as e:
            print(f"[Serial] Failed to open {self.port}: {e}")

    def move(self, dx: int, dy: int) -> None:
        raise NotImplementedError

    def click(self, button: str = "left") -> None:
        pass

    def reset(self) -> None:
        if self._ser and self._ser.is_open:
            self._ser.close()
            self._ser = None

    def is_available(self) -> bool:
        return self._ser is not None and self._ser.is_open


class MakcuBackend(SerialBackend):
    def move(self, dx: int, dy: int) -> None:
        if not self.is_available():
            return
        try:
            self._ser.write(f"M {int(dx)} {int(dy)}\n".encode())
        except Exception as e:
            print(f"[Makcu] Move error: {e}")

    def click(self, button: str = "left") -> None:
        if not self.is_available():
            return
        try:
            self._ser.write(b"C 1\n")
        except Exception as e:
            print(f"[Makcu] Click error: {e}")


class ArduinoBackend(SerialBackend):
    def move(self, dx: int, dy: int) -> None:
        if not self.is_available():
            return
        try:
            packet = bytes([0xAA, dx & 0xFF, (dx >> 8) & 0xFF, dy & 0xFF, (dy >> 8) & 0xFF])
            self._ser.write(packet)
        except Exception as e:
            print(f"[Arduino] Move error: {e}")


class RP2040Backend(SerialBackend):
    def move(self, dx: int, dy: int) -> None:
        if not self.is_available():
            return
        try:
            self._ser.write(f"{dx},{dy}\n".encode())
        except Exception as e:
            print(f"[RP2040] Move error: {e}")


BACKENDS = {
    "sendinput": SendInputBackend,
    "ds4_rewasd": DS4RewasdBackend,
    "makcu": MakcuBackend,
    "arduino": ArduinoBackend,
    "rp2040": RP2040Backend,
}


def create_input_backend(name: str, cfg: Config) -> InputBackend:
    cls = BACKENDS.get(name)
    if cls is None:
        return SendInputBackend()
    if name == "ds4_rewasd":
        return cls(cfg.ds4_rewasd_ip, cfg.ds4_rewasd_port)
    if name == "makcu":
        return cls(cfg.makcu_port)
    if name == "arduino":
        return cls(cfg.arduino_port)
    if name == "rp2040":
        return cls(cfg.rp2040_port)
    return cls()

# -----------------------------------------------------------------------------
# CORE
# -----------------------------------------------------------------------------

class Capture:
    def __init__(self, fov_size: int = 320, backend: str = "mss"):
        self.fov_size = fov_size
        self.backend = backend
        self._cap = None
        self._init()

    def _init(self):
        if self.backend == "mss":
            import mss
            self._cap = mss.mss()
        elif self.backend == "bettercam":
            try:
                import bettercam
                self._cap = bettercam.create(output_idx=0, output_color="BGR")
            except Exception as e:
                print(f"[Capture] bettercam failed: {e}, falling back to mss")
                import mss
                self.backend = "mss"
                self._cap = mss.mss()

    def get_region(self) -> Tuple[int, int, int, int]:
        user32 = ctypes.windll.user32
        screen_w = user32.GetSystemMetrics(0)
        screen_h = user32.GetSystemMetrics(1)
        cx = screen_w // 2
        cy = screen_h // 2
        half = self.fov_size // 2
        return (cx - half, cy - half, cx + half, cy + half)

    def capture(self):
        try:
            if self.backend == "mss":
                left, top, right, bottom = self.get_region()
                sct_img = self._cap.grab({"left": left, "top": top, "width": right - left, "height": bottom - top})
                if sct_img is None:
                    return None
                import numpy as np
                return np.asarray(sct_img)[:, :, :3]
            elif self.backend == "bettercam":
                return self._cap.get_frame(self.fov_size)
        except Exception as e:
            print(f"[Capture] Error: {e}")
            return None
        return None

    def update_fov(self, size: int):
        self.fov_size = size

    def close(self):
        if self._cap:
            if self.backend == "bettercam":
                self._cap.stop()
            elif self.backend == "mss":
                self._cap.close()
            self._cap = None


class Inference:
    """ONNX Runtime inference with Clarity-style encrypted model loading."""

    def __init__(self, model_path: str, input_size: int = 480):
        self.model_path = model_path
        self.input_size = input_size
        self.model_h = input_size
        self.model_w = input_size
        self.session = None
        self.input_name = None
        self._img_buf = None
        self._load()

    def _load(self):
        import onnxruntime as ort

        # Decrypt model in memory
        model_data = decrypt_model_file(self.model_path)

        # Provider chain: DirectML adapter 0, adapter 1, then CPU
        _avail = ort.get_available_providers()
        _attempts = []
        if "DmlExecutionProvider" in _avail:
            _attempts.append([("DmlExecutionProvider", {"device_id": 0})])
            _attempts.append([("DmlExecutionProvider", {"device_id": 1})])
        _attempts.append(["CPUExecutionProvider"])

        opts = ort.SessionOptions()
        opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL

        self.session = None
        for prov in _attempts:
            try:
                self.session = ort.InferenceSession(model_data, sess_options=opts, providers=prov)
                _pname = prov[0][0] if isinstance(prov[0], tuple) else prov[0]
                _devid = prov[0][1].get("device_id") if isinstance(prov[0], tuple) else None
                print(f"[Inference] ONNX session OK on {_pname}" + (f" (device {_devid})" if _devid is not None else ""))
                break
            except Exception as e:
                print(f"[Inference] Provider {prov} unavailable: {e}")

        if self.session is None:
            raise RuntimeError("No compatible ONNX provider found")

        self.input_name = self.session.get_inputs()[0].name
        _inp_shape = self.session.get_inputs()[0].shape
        self.model_h = _inp_shape[2] if isinstance(_inp_shape[2], int) and _inp_shape[2] > 0 else self.input_size
        self.model_w = _inp_shape[3] if isinstance(_inp_shape[3], int) and _inp_shape[3] > 0 else self.input_size
        self._img_buf = np.empty((1, 3, self.model_h, self.model_w), dtype=np.float32)

    def preprocess(self, frame):
        import cv2
        h, w = frame.shape[:2]
        scale = min(self.model_h / h, self.model_w / w)
        new_h, new_w = int(h * scale), int(w * scale)
        pad_h = self.model_h - new_h
        pad_w = self.model_w - new_w
        resized = cv2.resize(frame, (new_w, new_h), interpolation=cv2.INTER_LINEAR)
        padded = cv2.copyMakeBorder(resized, 0, pad_h, 0, pad_w, cv2.BORDER_CONSTANT, value=(114, 114, 114))
        rgb = cv2.cvtColor(padded, cv2.COLOR_BGR2RGB)
        normalized = rgb.astype(np.float32) / 255.0
        np.transpose(normalized, (2, 0, 1), out=self._img_buf[0])
        return self._img_buf

    def run(self, frame):
        if self.session is None:
            return []
        img = self.preprocess(frame)
        outputs = self.session.run(None, {self.input_name: img})
        return outputs[0]

    def close(self):
        self.session = None


def _iou(a, b):
    ax1, ay1, ax2, ay2 = a[:4]
    bx1, by1, bx2, by2 = b[:4]
    ix1 = max(ax1, bx1)
    iy1 = max(ay1, by1)
    ix2 = min(ax2, bx2)
    iy2 = min(ay2, by2)
    iw = max(0.0, ix2 - ix1)
    ih = max(0.0, iy2 - iy1)
    inter = iw * ih
    ua = (ax2 - ax1) * (ay2 - ay1) + (bx2 - bx1) * (by2 - by1) - inter
    return inter / ua if ua > 0 else 0.0


def _nms(dets, iou_thresh):
    keep = []
    while dets:
        best = dets[0]
        keep.append(best)
        dets = [d for d in dets[1:] if _iou(best[:4], d[:4]) < iou_thresh]
    return keep


def _postprocess_native(detections, conf_threshold, iou_threshold):
    """Input [1, N, 6] -> xyxy + conf + class_id."""
    import numpy as np
    if detections.ndim == 3:
        detections = detections[0]
    mask = detections[:, 4] >= conf_threshold
    dets = detections[mask]
    if len(dets) == 0:
        return []
    boxes = [[float(d[0]), float(d[1]), float(d[2]), float(d[3]), float(d[4]), int(d[5])] for d in dets]
    boxes = sorted(boxes, key=lambda x: x[4], reverse=True)
    return _nms(boxes, iou_threshold)


def _postprocess_raw_yolo(output, conf_threshold, iou_threshold, maxdet=100):
    """Input [1, 4+nc, anchors] -> xywh center + class scores."""
    import numpy as np
    pred = np.squeeze(output, axis=0).T  # [anchors, 4+nc]
    num_classes = pred.shape[1] - 4
    boxes_xywh = pred[:, :4]
    class_scores = pred[:, 4:]
    if num_classes == 1:
        confidence = class_scores[:, 0]
        class_id = np.zeros(len(confidence), dtype=np.int32)
    else:
        class_id = np.argmax(class_scores, axis=1)
        confidence = class_scores[np.arange(len(class_scores)), class_id]
    mask = confidence >= conf_threshold
    if not np.any(mask):
        return []
    bx = boxes_xywh[mask]
    cf = confidence[mask]
    ci = class_id[mask]
    x1 = bx[:, 0] - bx[:, 2] / 2
    y1 = bx[:, 1] - bx[:, 3] / 2
    x2 = bx[:, 0] + bx[:, 2] / 2
    y2 = bx[:, 1] + bx[:, 3] / 2
    order = np.argsort(-cf)
    dets = [[float(x1[i]), float(y1[i]), float(x2[i]), float(y2[i]), float(cf[i]), int(ci[i])] for i in order]
    return _nms(dets, iou_threshold)[:maxdet]


def postprocess(detections, conf_threshold: float = 0.4, iou_threshold: float = 0.45):
    import numpy as np
    if detections is None or detections.size == 0:
        return []
    if detections.ndim == 3:
        _, d1, d2 = detections.shape
        # Native [1, N, 6] where d2 == 6
        if d2 == 6:
            return _postprocess_native(detections, conf_threshold, iou_threshold)
        # Raw YOLO [1, 4+nc, anchors] where d1 >= 5
        if d1 >= 5:
            return _postprocess_raw_yolo(detections, conf_threshold, iou_threshold)
    elif detections.ndim == 2:
        # Could be [N, 6] native
        if detections.shape[1] == 6:
            return _postprocess_native(detections[np.newaxis, ...], conf_threshold, iou_threshold)
    return []


class TargetTracker:
    def __init__(self, match_iou: float = 0.30, switch_ratio: float = 0.55, grace_frames: int = 5):
        self.match_iou = match_iou
        self.switch_ratio = switch_ratio
        self.grace_frames = grace_frames
        self._prev_box = None
        self._no_detect_frames = 0
        self._switched = False

    def _center_dist2(self, a, b):
        acx = (a[0] + a[2]) * 0.5
        acy = (a[1] + a[3]) * 0.5
        bcx = (b[0] + b[2]) * 0.5
        bcy = (b[1] + b[3]) * 0.5
        return (acx - bcx) ** 2 + (acy - bcy) ** 2

    def _matches(self, det, prev):
        if _iou(det, prev) >= self.match_iou:
            return True
        gate = 0.6 * max(prev[2] - prev[0], prev[3] - prev[1])
        return self._center_dist2(det, prev) <= gate * gate

    def select(self, detections, cx: float, cy: float):
        cands = [(det, ((det[0] + det[2]) * 0.5 - cx) ** 2 + ((det[1] + det[3]) * 0.5 - cy) ** 2) for det in detections]
        best = None
        best_d = float("inf")
        for det, d2 in cands:
            if d2 < best_d:
                best_d = d2
                best = det
        cont = None
        cont_d = float("inf")
        if self._prev_box is not None:
            for det, d2 in cands:
                if self._matches(det, self._prev_box) and d2 < cont_d:
                    cont_d = d2
                    cont = det
        target = None
        if cont is not None and best is not None and best is not cont and best_d < cont_d * self.switch_ratio:
            target = best
            self._switched = True
        elif cont is not None:
            target = cont
            self._switched = False
        elif best is not None:
            target = best
            self._switched = (self._prev_box is not None)
        else:
            self._no_detect_frames += 1
        if target is not None:
            self._prev_box = target
            self._no_detect_frames = 0
        elif self._no_detect_frames >= self.grace_frames:
            self._prev_box = None
            self._switched = False
        return target

    def reset(self):
        self._prev_box = None
        self._no_detect_frames = 0
        self._switched = False


class AimController:
    def __init__(self):
        self._prev_x = 0.0
        self._prev_y = 0.0

    def compute(self, target_x, target_y, center_x, center_y, strength, smoothing,
                deadzone_x, deadzone_y, micro_zone, micro_gain, response_curve):
        x_err = target_x - center_x
        y_err = target_y - center_y
        x_adj = max(0.0, abs(x_err) - deadzone_x)
        y_adj = max(0.0, abs(y_err) - deadzone_y)
        if x_adj <= 0.0 and y_adj <= 0.0:
            self._prev_x = 0.0
            self._prev_y = 0.0
            return (0.0, 0.0)
        x_adj = math.copysign(x_adj, x_err)
        y_adj = math.copysign(y_adj, y_err)

        def curve(v):
            if response_curve == 1.0:
                return v
            sign = 1.0 if v >= 0 else -1.0
            return sign * (abs(v) ** response_curve)

        x_resp = curve(x_adj)
        y_resp = curve(y_adj)
        dist = math.hypot(x_err, y_err)
        gain = strength * (micro_gain if dist < micro_zone else 1.0)
        raw_x = x_resp * gain
        raw_y = y_resp * gain
        beta = 1.0 - smoothing * 0.9
        out_x = beta * raw_x + (1.0 - beta) * self._prev_x
        out_y = beta * raw_y + (1.0 - beta) * self._prev_y
        self._prev_x = out_x
        self._prev_y = out_y
        return (out_x, out_y)

    def reset(self):
        self._prev_x = 0.0
        self._prev_y = 0.0


def annotate_frame(frame, center_x: float, center_y: float, fov: float,
                   target, detections, draw_fov: bool, draw_boxes: bool, draw_tracers: bool):
    import cv2
    annotated = frame.copy()
    h, w = annotated.shape[:2]
    cx, cy = int(center_x), int(center_y)
    radius = int(fov / 2.0)

    if draw_fov:
        cv2.circle(annotated, (cx, cy), radius, (0, 255, 0), 1)

    for det in detections:
        x1, y1, x2, y2, conf, cls_id = det
        ix1, iy1, ix2, iy2 = int(x1), int(y1), int(x2), int(y2)
        if draw_boxes:
            color = (0, 0, 255) if target is not None and det is target else (255, 0, 0)
            cv2.rectangle(annotated, (ix1, iy1), (ix2, iy2), color, 1)
            cv2.putText(annotated, f"{conf:.2f}", (ix1, max(iy1 - 5, 10)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.4, color, 1)
        if draw_tracers:
            cv2.line(annotated, (cx, cy), ((ix1 + ix2) // 2, (iy1 + iy2) // 2), (0, 255, 255), 1)

    if target is not None:
        tx = int((target[0] + target[2]) / 2.0)
        ty = int((target[1] + target[3]) / 2.0)
        cv2.circle(annotated, (tx, ty), 3, (0, 255, 0), -1)

    return annotated


class Triggerbot:
    def __init__(self):
        self._in_box = False
        self._fired = False
        self._entry_time = 0.0
        self._last_shot = 0.0

    def update(self, on_target: bool, enabled: bool, held: bool, mode: str,
               settle_s: float, pump_s: float, input_backend: InputBackend) -> None:
        if not enabled or not held:
            self._in_box = False
            self._fired = False
            return

        now = time.perf_counter()
        if not on_target:
            self._in_box = False
            self._fired = False
            return

        if not self._in_box:
            self._in_box = True
            self._fired = False
            self._entry_time = now
            return

        if not self._fired and now - self._entry_time >= settle_s:
            input_backend.click("left")
            self._fired = True
            self._last_shot = now
            return

        if self._fired and mode == "auto":
            if now - self._last_shot >= pump_s:
                input_backend.click("left")
                self._last_shot = now

    def reset(self):
        self._in_box = False
        self._fired = False
        self._entry_time = 0.0
        self._last_shot = 0.0

# -----------------------------------------------------------------------------
# HOTKEYS
# -----------------------------------------------------------------------------

try:
    import keyboard
    KEYBOARD_AVAILABLE = True
except Exception:
    KEYBOARD_AVAILABLE = False

try:
    import mouse
    MOUSE_AVAILABLE = True
except Exception:
    MOUSE_AVAILABLE = False


def key_held(key_name: str) -> bool:
    if not KEYBOARD_AVAILABLE:
        return False
    try:
        return keyboard.is_pressed(key_name)
    except Exception:
        return False


def mouse_held(button: str = "right") -> bool:
    if not MOUSE_AVAILABLE:
        return False
    try:
        return mouse.is_pressed(button)
    except Exception:
        return False

# -----------------------------------------------------------------------------
# GUI
# -----------------------------------------------------------------------------

try:
    from PySide6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QTabWidget, QLabel, QLineEdit, QPushButton, QSlider, QComboBox,
        QCheckBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit, QMessageBox
    )
    from PySide6.QtCore import Qt, Signal
    PYSIDE_AVAILABLE = True
except Exception:
    PYSIDE_AVAILABLE = False


if PYSIDE_AVAILABLE:
    class MainWindow(QMainWindow):
        toggle_running = Signal(bool)
        log_signal = Signal(str)
        runtime_finished = Signal()
        settings_changed = Signal()
        visibility_signal = Signal()

        def __init__(self, config_manager: ConfigManager):
            super().__init__()
            self.cfg = config_manager
            self.setWindowTitle("Clarity V3")
            self.setMinimumSize(800, 600)
            self._build_ui()
            self._load_settings()
            self.log_signal.connect(self.log_msg)
            self.visibility_signal.connect(self._toggle_visibility)

        def _build_ui(self):
            central = QWidget()
            self.setCentralWidget(central)
            layout = QVBoxLayout(central)
            header = QHBoxLayout()
            header.addWidget(QLabel("<h1>Clarity V3</h1>"))
            header.addStretch()
            self.hide_btn = QPushButton("Hide")
            self.hide_btn.setToolTip("Press Insert to toggle visibility")
            self.hide_btn.clicked.connect(self._toggle_visibility)
            header.addWidget(self.hide_btn)
            self.run_btn = QPushButton("Stop")
            self.run_btn.setCheckable(True)
            self.run_btn.setChecked(True)
            self.run_btn.setStyleSheet("QPushButton:checked { background-color: #e74c3c; color: white; }")
            self.run_btn.clicked.connect(self._on_run_clicked)
            header.addWidget(self.run_btn)
            layout.addLayout(header)

            tabs = QTabWidget()
            tabs.addTab(self._aim_tab(), "Aim")
            tabs.addTab(self._trigger_tab(), "Trigger")
            tabs.addTab(self._input_tab(), "Input")
            tabs.addTab(self._model_tab(), "Model")
            tabs.addTab(self._visuals_tab(), "Visuals")
            layout.addWidget(tabs)

            layout.addWidget(QLabel("Log"))
            self.log = QPlainTextEdit()
            self.log.setReadOnly(True)
            self.log.setMaximumBlockCount(200)
            layout.addWidget(self.log)

        def _aim_tab(self):
            w = QWidget()
            layout = QVBoxLayout(w)
            self.aim_enabled_cb = QCheckBox("Aim Enabled")
            layout.addWidget(self.aim_enabled_cb)
            row = QHBoxLayout()
            row.addWidget(QLabel("Aim Hotkey"))
            self.aim_hotkey = QLineEdit()
            row.addWidget(self.aim_hotkey)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Aim Bone"))
            self.aim_bone = QComboBox()
            self.aim_bone.addItems(["head", "neck", "torso", "custom"])
            row.addWidget(self.aim_bone)
            row.addWidget(QLabel("Custom Offset"))
            self.custom_offset = QDoubleSpinBox()
            self.custom_offset.setRange(0.0, 1.0)
            self.custom_offset.setSingleStep(0.01)
            row.addWidget(self.custom_offset)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Regular FOV"))
            self.regular_fov = QSpinBox()
            self.regular_fov.setRange(10, 1000)
            row.addWidget(self.regular_fov)
            row.addWidget(QLabel("ADS FOV"))
            self.ads_fov = QSpinBox()
            self.ads_fov.setRange(10, 1000)
            row.addWidget(self.ads_fov)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Regular Strength"))
            self.regular_strength = QDoubleSpinBox()
            self.regular_strength.setRange(0.01, 1.0)
            self.regular_strength.setSingleStep(0.01)
            row.addWidget(self.regular_strength)
            row.addWidget(QLabel("ADS Strength"))
            self.ads_strength = QDoubleSpinBox()
            self.ads_strength.setRange(0.01, 1.0)
            self.ads_strength.setSingleStep(0.01)
            row.addWidget(self.ads_strength)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Smoothing"))
            self.smoothing = QSlider(Qt.Horizontal)
            self.smoothing.setRange(1, 100)
            self.smoothing_val = QLabel("50")
            self.smoothing.valueChanged.connect(lambda v: self.smoothing_val.setText(str(v)))
            row.addWidget(self.smoothing)
            row.addWidget(self.smoothing_val)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Deadzone X"))
            self.deadzone_x = QDoubleSpinBox()
            self.deadzone_x.setRange(0.0, 50.0)
            self.deadzone_x.setSingleStep(0.5)
            row.addWidget(self.deadzone_x)
            row.addWidget(QLabel("Deadzone Y"))
            self.deadzone_y = QDoubleSpinBox()
            self.deadzone_y.setRange(0.0, 50.0)
            self.deadzone_y.setSingleStep(0.5)
            row.addWidget(self.deadzone_y)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Micro Zone"))
            self.micro_zone = QDoubleSpinBox()
            self.micro_zone.setRange(0.0, 100.0)
            self.micro_zone.setSingleStep(0.5)
            row.addWidget(self.micro_zone)
            row.addWidget(QLabel("Micro Gain"))
            self.micro_gain = QDoubleSpinBox()
            self.micro_gain.setRange(0.01, 1.0)
            self.micro_gain.setSingleStep(0.01)
            row.addWidget(self.micro_gain)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Response Curve"))
            self.response_curve = QDoubleSpinBox()
            self.response_curve.setRange(0.5, 3.0)
            self.response_curve.setSingleStep(0.05)
            row.addWidget(self.response_curve)
            layout.addLayout(row)
            layout.addStretch()
            return w

        def _trigger_tab(self):
            w = QWidget()
            layout = QVBoxLayout(w)
            self.trigger_enabled_cb = QCheckBox("Triggerbot Enabled")
            layout.addWidget(self.trigger_enabled_cb)
            row = QHBoxLayout()
            row.addWidget(QLabel("Trigger Hotkey"))
            self.trigger_hotkey = QLineEdit()
            row.addWidget(self.trigger_hotkey)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Trigger Mode"))
            self.trigger_mode = QComboBox()
            self.trigger_mode.addItems(["semi", "auto"])
            row.addWidget(self.trigger_mode)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Settle Time (ms)"))
            self.trigger_settle_ms = QDoubleSpinBox()
            self.trigger_settle_ms.setRange(0.0, 1000.0)
            self.trigger_settle_ms.setSingleStep(5.0)
            row.addWidget(self.trigger_settle_ms)
            row.addWidget(QLabel("Pump Time (ms)"))
            self.trigger_pump_ms = QDoubleSpinBox()
            self.trigger_pump_ms.setRange(0.0, 1000.0)
            self.trigger_pump_ms.setSingleStep(5.0)
            row.addWidget(self.trigger_pump_ms)
            layout.addLayout(row)
            layout.addStretch()
            return w

        def _input_tab(self):
            w = QWidget()
            layout = QVBoxLayout(w)
            row = QHBoxLayout()
            row.addWidget(QLabel("Input Backend"))
            self.input_backend = QComboBox()
            self.input_backend.addItems(["sendinput", "ds4_rewasd", "makcu", "arduino", "rp2040"])
            self.input_backend.currentTextChanged.connect(self._on_input_backend_changed)
            row.addWidget(self.input_backend)
            layout.addLayout(row)
            self.ds4_row = QHBoxLayout()
            self.ds4_row.addWidget(QLabel("DS4/reWASD IP"))
            self.ds4_ip = QLineEdit()
            self.ds4_row.addWidget(self.ds4_ip)
            self.ds4_row.addWidget(QLabel("Port"))
            self.ds4_port = QSpinBox()
            self.ds4_port.setRange(1, 65535)
            self.ds4_row.addWidget(self.ds4_port)
            layout.addLayout(self.ds4_row)
            self.serial_row = QHBoxLayout()
            self.serial_row.addWidget(QLabel("Serial Port"))
            self.serial_port = QLineEdit()
            self.serial_row.addWidget(self.serial_port)
            layout.addLayout(self.serial_row)
            layout.addStretch()
            return w

        def _on_input_backend_changed(self, backend: str):
            is_ds4 = backend == "ds4_rewasd"
            is_serial = backend in ("makcu", "arduino", "rp2040")
            for i in range(self.ds4_row.count()):
                item = self.ds4_row.itemAt(i)
                if item and item.widget():
                    item.widget().setVisible(is_ds4)
            for i in range(self.serial_row.count()):
                item = self.serial_row.itemAt(i)
                if item and item.widget():
                    item.widget().setVisible(is_serial)

        def _scan_models(self):
            extra_dir = Path(__file__).resolve().parent / "extra"
            models = []
            if extra_dir.exists():
                models = sorted(p.name for p in extra_dir.glob("*.onnx"))
            self.model_path.clear()
            self.model_path.addItems(models if models else ["no models found"])

        def _on_model_changed(self, name: str):
            if name and name != "no models found":
                extra_dir = Path(__file__).resolve().parent / "extra"
                self.cfg.update(model_path=str(extra_dir / name))

        def _model_tab(self):
            w = QWidget()
            layout = QVBoxLayout(w)
            row = QHBoxLayout()
            row.addWidget(QLabel("Model"))
            self.model_path = QComboBox()
            self.model_path.setEditable(False)
            self._scan_models()
            self.model_path.currentTextChanged.connect(self._on_model_changed)
            row.addWidget(self.model_path)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Confidence"))
            self.confidence = QDoubleSpinBox()
            self.confidence.setRange(0.01, 1.0)
            self.confidence.setSingleStep(0.01)
            row.addWidget(self.confidence)
            row.addWidget(QLabel("NMS"))
            self.nms = QDoubleSpinBox()
            self.nms.setRange(0.01, 1.0)
            self.nms.setSingleStep(0.01)
            row.addWidget(self.nms)
            layout.addLayout(row)
            row = QHBoxLayout()
            row.addWidget(QLabel("Inference Device"))
            self.inference_device = QComboBox()
            self.inference_device.addItems(["auto", "cuda", "dml", "cpu"])
            row.addWidget(self.inference_device)
            layout.addLayout(row)
            nms_lbl = QLabel("NMS: lowers overlapping detections. Higher = more duplicates, lower = stricter merging.")
            nms_lbl.setWordWrap(True)
            nms_lbl.setStyleSheet("color: #8a8a8a; font-size: 11px;")
            layout.addWidget(nms_lbl)
            layout.addStretch()
            return w

        def _visuals_tab(self):
            w = QWidget()
            layout = QVBoxLayout(w)
            self.overlay_enabled_cb = QCheckBox("Preview Enabled")
            layout.addWidget(self.overlay_enabled_cb)
            self.draw_fov_cb = QCheckBox("Draw FOV")
            layout.addWidget(self.draw_fov_cb)
            self.draw_boxes_cb = QCheckBox("Draw Boxes")
            layout.addWidget(self.draw_boxes_cb)
            self.draw_tracers_cb = QCheckBox("Draw Tracers")
            layout.addWidget(self.draw_tracers_cb)
            layout.addStretch()
            return w

        def _load_settings(self):
            c = self.cfg.get()
            self.aim_enabled_cb.setChecked(c.aim_enabled)
            self.aim_hotkey.setText(c.aim_hotkey)
            self.aim_bone.setCurrentText(c.aim_bone)
            self.custom_offset.setValue(c.custom_offset)
            self.trigger_enabled_cb.setChecked(c.trigger_enabled)
            self.trigger_hotkey.setText(c.trigger_hotkey)
            self.trigger_mode.setCurrentText(c.trigger_mode)
            self.trigger_settle_ms.setValue(c.trigger_settle_ms)
            self.trigger_pump_ms.setValue(c.trigger_pump_ms)
            self.regular_fov.setValue(int(c.regular_fov))
            self.ads_fov.setValue(int(c.ads_fov))
            self.regular_strength.setValue(c.regular_strength)
            self.ads_strength.setValue(c.ads_strength)
            self.smoothing.setValue(int(c.smoothing))
            self.smoothing_val.setText(str(int(c.smoothing)))
            self.deadzone_x.setValue(c.deadzone_x)
            self.deadzone_y.setValue(c.deadzone_y)
            self.micro_zone.setValue(c.micro_zone)
            self.micro_gain.setValue(c.micro_gain)
            self.response_curve.setValue(c.response_curve)
            self.input_backend.setCurrentText(c.input_backend)
            self._on_input_backend_changed(c.input_backend)
            self.ds4_ip.setText(c.ds4_rewasd_ip)
            self.ds4_port.setValue(c.ds4_rewasd_port)
            self.serial_port.setText(c.makcu_port)
            model_name = Path(c.model_path).name if c.model_path else ""
            idx = self.model_path.findText(model_name)
            if idx >= 0:
                self.model_path.setCurrentIndex(idx)
            self.confidence.setValue(c.confidence_threshold)
            self.nms.setValue(c.nms_threshold)
            self.inference_device.setCurrentText(c.inference_device)
            self.overlay_enabled_cb.setChecked(c.overlay_enabled)
            self.draw_fov_cb.setChecked(c.draw_fov)
            self.draw_boxes_cb.setChecked(c.draw_boxes)
            self.draw_tracers_cb.setChecked(c.draw_tracers)

        def _save_settings(self):
            self.cfg.update(
                aim_enabled=self.aim_enabled_cb.isChecked(),
                aim_hotkey=self.aim_hotkey.text(),
                aim_bone=self.aim_bone.currentText(),
                custom_offset=self.custom_offset.value(),
                trigger_enabled=self.trigger_enabled_cb.isChecked(),
                trigger_hotkey=self.trigger_hotkey.text(),
                trigger_mode=self.trigger_mode.currentText(),
                trigger_settle_ms=self.trigger_settle_ms.value(),
                trigger_pump_ms=self.trigger_pump_ms.value(),
                regular_fov=self.regular_fov.value(),
                ads_fov=self.ads_fov.value(),
                regular_strength=self.regular_strength.value(),
                ads_strength=self.ads_strength.value(),
                smoothing=self.smoothing.value(),
                deadzone_x=self.deadzone_x.value(),
                deadzone_y=self.deadzone_y.value(),
                micro_zone=self.micro_zone.value(),
                micro_gain=self.micro_gain.value(),
                response_curve=self.response_curve.value(),
                input_backend=self.input_backend.currentText(),
                ds4_rewasd_ip=self.ds4_ip.text(),
                ds4_rewasd_port=self.ds4_port.value(),
                makcu_port=self.serial_port.text(),
                arduino_port=self.serial_port.text(),
                rp2040_port=self.serial_port.text(),
                model_path=str(Path(__file__).resolve().parent / "extra" / self.model_path.currentText()),
                confidence_threshold=self.confidence.value(),
                nms_threshold=self.nms.value(),
                inference_device=self.inference_device.currentText(),
                overlay_enabled=self.overlay_enabled_cb.isChecked(),
                draw_fov=self.draw_fov_cb.isChecked(),
                draw_boxes=self.draw_boxes_cb.isChecked(),
                draw_tracers=self.draw_tracers_cb.isChecked(),
            )

        def _on_run_clicked(self):
            running = self.run_btn.isChecked()
            self.run_btn.setText("Stop" if running else "Start")
            self._save_settings()
            self.toggle_running.emit(running)

        def _toggle_visibility(self):
            if self.isVisible():
                self.hide()
                self.hide_btn.setText("Show")
            else:
                self.show()
                self.hide_btn.setText("Hide")

        def log_msg(self, msg: str):
            self.log.appendPlainText(msg)
else:
    MainWindow = None

# -----------------------------------------------------------------------------
# RUNTIME THREAD
# -----------------------------------------------------------------------------

class RuntimeThread(threading.Thread):
    def __init__(self, window: "MainWindow"):
        super().__init__(daemon=True)
        self.window = window
        self.cfg = window.cfg
        self._running = threading.Event()
        self._capture = None
        self._inference = None
        self._tracker = None
        self._aim = None
        self._triggerbot = None
        self._input = None
        self._frame_count = 0

    def stop(self):
        self._running.clear()

    def _log(self, msg: str):
        try:
            self.window.log_signal.emit(msg)
        except Exception:
            pass

    def run(self):
        import cv2
        import numpy as np
        self._log("[Runtime] Initializing...")
        c = self.cfg.get()

        # Initialize components
        self._capture = Capture(c.fov_size, c.capture_backend)
        self._tracker = TargetTracker()
        self._aim = AimController()
        self._triggerbot = Triggerbot()

        try:
            self._inference = Inference(c.model_path, c.fov_size)
            self._log("[Runtime] Model loaded")
        except Exception as e:
            self._log(f"[Runtime] Failed to load model: {e}")
            return

        self._input = create_input_backend(c.input_backend, c)
        if not self._input.is_available():
            self._log(f"[Runtime] Input backend '{c.input_backend}' not available, falling back to SendInput")
            self._input = SendInputBackend()

        center_x = c.fov_size / 2.0
        center_y = c.fov_size / 2.0
        frame_time = 1.0 / max(1, c.capture_fps)
        self._running.set()
        self._log("[Runtime] Loop started")

        while self._running.is_set():
            loop_start = time.perf_counter()
            try:
                c = self.cfg.get()
                self._capture.update_fov(c.fov_size)
                center_x = c.fov_size / 2.0
                center_y = c.fov_size / 2.0

                frame = self._capture.capture()
                if frame is None:
                    time.sleep(0.001)
                    continue

                outputs = self._inference.run(frame)
                detections = postprocess(outputs, c.confidence_threshold, c.nms_threshold)
                target = self._tracker.select(detections, center_x, center_y)

                if target is not None and c.aim_enabled and key_held(c.aim_hotkey):
                    x1, y1, x2, y2, conf, cls_id = target
                    bbox_h = y2 - y1
                    if c.aim_bone == "head":
                        aim_frac = 0.10
                    elif c.aim_bone == "neck":
                        aim_frac = 0.20
                    elif c.aim_bone == "torso":
                        aim_frac = 0.35
                    else:
                        aim_frac = c.custom_offset
                    target_x = (x1 + x2) / 2.0
                    target_y = y1 + aim_frac * bbox_h

                    # Determine if ADS based on right mouse button
                    is_ads = mouse_held("right")
                    fov = c.ads_fov if is_ads else c.regular_fov
                    strength = c.ads_strength if is_ads else c.regular_strength

                    # Check if target is within FOV
                    dist = math.hypot(target_x - center_x, target_y - center_y)
                    if dist <= fov / 2.0:
                        dx, dy = self._aim.compute(
                            target_x, target_y, center_x, center_y,
                            strength, c.smoothing / 100.0,
                            c.deadzone_x, c.deadzone_y,
                            c.micro_zone, c.micro_gain, c.response_curve
                        )
                        if dx != 0.0 or dy != 0.0:
                            self._input.move(int(round(dx)), int(round(dy)))
                else:
                    self._aim.reset()

                # Triggerbot logic
                if target is not None:
                    on_target = (target[0] <= center_x <= target[2] and target[1] <= center_y <= target[3])
                    self._triggerbot.update(
                        on_target=on_target,
                        enabled=c.trigger_enabled,
                        held=key_held(c.trigger_hotkey),
                        mode=c.trigger_mode,
                        settle_s=c.trigger_settle_ms / 1000.0,
                        pump_s=c.trigger_pump_ms / 1000.0,
                        input_backend=self._input
                    )
                else:
                    self._triggerbot.reset()

                # Overlay logic (throttled to ~30 FPS)
                if c.overlay_enabled:
                    self._frame_count += 1
                    if self._frame_count % 4 == 0:
                        is_ads = mouse_held("right")
                        fov = c.ads_fov if is_ads else c.regular_fov
                        annotated = annotate_frame(
                            frame, center_x, center_y, fov,
                            target, detections,
                            c.draw_fov, c.draw_boxes, c.draw_tracers
                        )
                        try:
                            cv2.imshow("Clarity V3 Preview", annotated)
                            if cv2.waitKey(1) & 0xFF == ord("q"):
                                self._running.clear()
                        except Exception as e:
                            self._log(f"[Overlay] Error: {e}")

            except Exception as e:
                self._log(f"[Runtime] Error: {e}")

            elapsed = time.perf_counter() - loop_start
            sleep_time = max(0.0, frame_time - elapsed)
            if sleep_time > 0:
                time.sleep(sleep_time)

        try:
            cv2.destroyWindow("Clarity V3 Preview")
        except Exception:
            pass

        self._log("[Runtime] Loop stopped")
        self._cleanup()
        try:
            self.window.runtime_finished.emit()
        except Exception:
            pass

    def _cleanup(self):
        if self._capture:
            self._capture.close()
        if self._inference:
            self._inference.close()
        if self._input:
            self._input.reset()
        self._tracker.reset()
        self._aim.reset()
        if self._triggerbot:
            self._triggerbot.reset()

# -----------------------------------------------------------------------------
# ENTRY POINT
# -----------------------------------------------------------------------------

def main():
    # TEST MODE: Auth is bypassed for internal testing.
    print("[TEST MODE] Auth bypassed.")
    auth = AuthClient("", "", "")
    # In the shipping build, this should prompt for a key and call auth.login(key).

    if not PYSIDE_AVAILABLE:
        print("PySide6 not installed. Run install.bat first.")
        return

    app = QApplication(sys.argv)
    window = MainWindow(cfg)

    runtime = None

    def on_toggle(running: bool):
        nonlocal runtime
        if running:
            # Stop any previous thread cleanly
            if runtime is not None and runtime.is_alive():
                runtime.stop()
                runtime.join(timeout=1.0)
            # Create a fresh thread so Start works after Stop or failure
            runtime = RuntimeThread(window)
            runtime.start()
        else:
            if runtime is not None:
                runtime.stop()
                runtime.join(timeout=1.0)

    def on_finished():
        window.run_btn.setChecked(False)
        window.run_btn.setText("Start")

    window.toggle_running.connect(on_toggle)
    window.runtime_finished.connect(on_finished)

    def _insert_hotkey_loop():
        try:
            import keyboard
            while True:
                try:
                    if keyboard.is_pressed("insert"):
                        window.visibility_signal.emit()
                        while keyboard.is_pressed("insert"):
                            pass
                except Exception:
                    pass
                time.sleep(0.1)
        except Exception:
            pass

    threading.Thread(target=_insert_hotkey_loop, daemon=True).start()

    window.show()
    on_toggle(True)
    app.exec()
    if runtime is not None:
        runtime.stop()
        if runtime.is_alive():
            runtime.join(timeout=2.0)


if __name__ == "__main__":
    main()
