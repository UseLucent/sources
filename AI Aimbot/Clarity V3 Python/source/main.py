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
import atexit
import ctypes
import ctypes.wintypes as _wt
import socket
import urllib.request
from abc import ABC, abstractmethod
from dataclasses import dataclass, asdict
from typing import Optional, Tuple, List

# -----------------------------------------------------------------------------
# LAZY HEAVY IMPORTS (cv2 / numpy)
# -----------------------------------------------------------------------------
# cv2 and numpy are only needed once the detection loop starts, and on machines
# with a broken cv2 install the GUI must still launch (GUI-only fallback in
# main_newgui). Importing them at module scope would kill the GUI on those
# machines, so they load on first use and are cached as module globals.
np = None
cv2 = None


def _lazy_np():
    global np
    if np is None:
        import numpy as _m
        np = _m
    return np


def _lazy_cv2():
    global cv2
    if cv2 is None:
        import cv2 as _m
        cv2 = _m
    return cv2


def _console_alert(title: str, lines) -> None:
    """Pop a real console window with a warning even in the windowed ship build
    (--windows-console-mode=disable means there is normally no console at all).
    Used for performance-critical fallbacks the user must not miss."""
    try:
        k32 = ctypes.windll.kernel32
        if not k32.GetConsoleWindow():
            k32.AllocConsole()
        hwnd = k32.GetConsoleWindow()
        if not hwnd:
            return
        k32.SetConsoleTitleW(str(title))
        bar = "=" * 66
        text = "\r\n" + bar + "\r\n  " + str(title) + "\r\n" + bar + "\r\n"
        for ln in lines:
            text += "  " + str(ln) + "\r\n"
        text += bar + "\r\n\r\n"
        try:
            with open("CONOUT$", "w", encoding="utf-8", errors="replace") as con:
                con.write(text)
        except OSError:
            pass
        try:
            # topmost so it isn't hidden behind the game or the menu
            ctypes.windll.user32.SetWindowPos(
                _wt.HWND(hwnd), _wt.HWND(-1), 0, 0, 0, 0, 0x0001 | 0x0002)
        except Exception:
            pass
    except Exception:
        pass


def _pick_dml_adapter():
    """Return (dxgi_index, name) of the best GPU for DirectML: the adapter with
    the most dedicated VRAM, skipping software adapters (Microsoft Basic Render
    Driver). onnxruntime's DML device_id IS the DXGI adapter ordinal, so the
    index maps 1:1. On multi-GPU machines device 0 is often the iGPU - this
    picks the discrete card instead. Falls back to (0, 'default') on failure."""
    try:
        import uuid as _uuid

        class _DXGI_ADAPTER_DESC1(ctypes.Structure):
            _fields_ = [("Description", ctypes.c_wchar * 128),
                        ("VendorId", ctypes.c_uint32), ("DeviceId", ctypes.c_uint32),
                        ("SubSysId", ctypes.c_uint32), ("Revision", ctypes.c_uint32),
                        ("DedicatedVideoMemory", ctypes.c_size_t),
                        ("DedicatedSystemMemory", ctypes.c_size_t),
                        ("SharedSystemMemory", ctypes.c_size_t),
                        ("AdapterLuid", ctypes.c_int64)]

        dxgi = ctypes.windll.dxgi
        factory = ctypes.c_void_p()
        iid = _uuid.UUID("770aae78-f26f-4dba-a829-253c83d1b387").bytes_le  # IDXGIFactory1
        if dxgi.CreateDXGIFactory1(ctypes.c_char_p(iid), ctypes.byref(factory)) != 0:
            return 0, "default"
        try:
            fvtbl = ctypes.cast(factory, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
            EnumAdapters1 = ctypes.WINFUNCTYPE(
                ctypes.c_long, ctypes.c_void_p, ctypes.c_uint,
                ctypes.POINTER(ctypes.c_void_p))(fvtbl[12])
            best_idx, best_vram, best_name = 0, -1, "default"
            i = 0
            while True:
                adapter = ctypes.c_void_p()
                if EnumAdapters1(factory, i, ctypes.byref(adapter)) != 0:
                    break
                avtbl = ctypes.cast(adapter, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
                GetDesc1 = ctypes.WINFUNCTYPE(
                    ctypes.c_long, ctypes.c_void_p,
                    ctypes.POINTER(_DXGI_ADAPTER_DESC1))(avtbl[10])
                desc = _DXGI_ADAPTER_DESC1()
                GetDesc1(adapter, ctypes.byref(desc))
                ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(avtbl[2])(adapter)  # Release
                name = desc.Description or ""
                if "basic render" in name.lower():
                    i += 1
                    continue
                if desc.DedicatedVideoMemory > best_vram:
                    best_idx, best_vram, best_name = i, desc.DedicatedVideoMemory, name
                i += 1
            return best_idx, best_name
        finally:
            fvtbl = ctypes.cast(factory, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
            ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(fvtbl[2])(factory)      # Release
    except Exception:
        return 0, "default"

# -----------------------------------------------------------------------------
# CONFIGURATION
# -----------------------------------------------------------------------------

@dataclass
class Config:
    fov_size: int = 480
    capture_fps: int = 144
    capture_backend: str = "bettercam"
    model_path: str = "extra/fortnite.onnx"
    confidence_threshold: float = 0.40
    nms_threshold: float = 0.45
    inference_device: str = "auto"
    aim_enabled: bool = True
    aim_hotkey: str = "capslock"
    aim_bone: str = "head"
    custom_offset: float = 0.10
    regular_fov: float = 160.0
    ads_fov: float = 80.0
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
    # ds4 passthrough: read the player's physical controller and re-emit it +
    # AI aim on one always-live virtual Xbox pad (no KBM<->controller flicker).
    ds4_passthrough: bool = False
    ds4_pass_index: int = 0            # which physical controller (XInput slot 0-3)
    ds4_sensitivity: float = 1.0       # stick push multiplier (1.0 = 100px err -> full stick)
    makcu_port: str = "COM3"
    arduino_port: str = "COM3"
    rp2040_port: str = "COM3"
    overlay_enabled: bool = False
    draw_fov: bool = True
    draw_boxes: bool = True
    draw_tracers: bool = False
    # --- V2.2 pro feature ports ------------------------------------------
    overlay_fps: int = 60
    ignore_own_player: bool = False
    streamproof: bool = False
    panic_key: str = "none"
    menu_key: str = "insert"           # key that shows/hides the menu window
    fov_outlines: bool = False
    fov_color: str = "#6B00E8"
    crosshair_enabled: bool = False
    crosshair_size: int = 4
    crosshair_color: str = "#6B00E8"
    boxes_corner: bool = False
    boxes_outlines: bool = True
    boxes_color: str = "#6B00E8"
    tracers_from: str = "center"
    tracers_to: str = "bone"
    tracers_outlines: bool = False
    tracers_color: str = "#6B00E8"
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
        # epoch seconds when the subscription ends, None = lifetime / unknown.
        # login() should set this from the auth backend (1d/3d/1w/1mo/lifetime).
        self.expires_at = None

    def login(self, key: str) -> bool:
        # TODO: integrate real KeyAuth SDK (fill self.expires_at from subscription)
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
        self._cfg = None          # ConfigManager, set by the runtime for live sens
        self._connect()

    def _connect(self):
        try:
            self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        except Exception as e:
            print(f"[DS4Rewasd] Failed to create socket: {e}")

    def move(self, dx: int, dy: int) -> None:
        if self._sock is None:
            return
        # DS4 sensitivity: higher = more stick deflection per pixel of aim error.
        # max_delta is the aim error (px) that maps to full stick; scaling it by
        # the configured sensitivity lets the stick push be tuned per game.
        sens = 1.0
        if self._cfg is not None:
            try:
                sens = float(getattr(self._cfg.get(), "ds4_sensitivity", 1.0))
            except Exception:
                sens = 1.0
        max_delta = 100.0 / max(0.05, sens)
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


# -----------------------------------------------------------------------------
# ClarityAim: virtual USB HID mouse input method
# -----------------------------------------------------------------------------
# hc.dll creates a virtual USB mouse on the virtual-USB host controller, so
# movement enters Windows through the normal mouhid/mouclass PnP stack with a
# genuine USB device path (no SendInput injection signature). Aim deltas are
# pushed with SetMouseDeviceState(DX, DY, Buttons). A raw-input relay reads the
# physical mouse and a 1 kHz pump merges it with AI aim so both exit through the
# single virtual device. Requires the virtual-USB driver installed + reboot and
# hc.dll next to the exe (ClarityAim_installer.bat handles both).

class _CAServerConfig(ctypes.Structure):
    _fields_ = [
        ("addr", ctypes.c_char_p),
        ("connection_timeout_ms", ctypes.c_uint64),
        ("device_handler_connect_timeout_ms", ctypes.c_uint64),
        ("write_batch_flush_interval_ms", ctypes.c_uint32),
    ]


class _CAMouseState(ctypes.Structure):
    # Natural alignment (NOT packed): the CGO struct is default-aligned, so
    # there is 1 padding byte after Buttons and DX lands at offset 2.
    _fields_ = [
        ("Buttons", ctypes.c_uint8),
        ("DX", ctypes.c_int16),
        ("DY", ctypes.c_int16),
        ("Wheel", ctypes.c_int16),
        ("Pan", ctypes.c_int16),
    ]


_CA_BTN = {"left": 0x01, "right": 0x02, "middle": 0x04, "back": 0x08, "forward": 0x10}


def _ca_find_dll(name: str) -> Optional[str]:
    """Find hc.dll next to the exe / module / cwd (and extra\\)."""
    bases = [os.path.dirname(os.path.abspath(sys.executable)),
             os.path.dirname(os.path.abspath(__file__)),
             os.getcwd()]
    names = [name, "hc.dll"]
    seen, cands = set(), []
    for base in bases:
        if not base:
            continue
        for sub in (base, os.path.join(base, "extra")):
            for fn in names:
                p = os.path.join(sub, fn)
                if p not in seen:
                    seen.add(p)
                    cands.append(p)
    for p in cands:
        if os.path.isfile(p):
            return p
    return None


def _ca_stable_vidpid():
    """Per-machine-stable, per-user-unique USB VID/PID for the virtual mouse.
    Drawn from real mouse-vendor VIDs so each install looks like a normal branded
    mouse instead of the same fixed signature everyone shares (which anticheat
    could fingerprint). Stable per machine (seeded off the MAC) so it doesn't
    flip every launch, which would itself look suspicious."""
    import random as _r
    import uuid
    try:
        seed = uuid.getnode()          # MAC-derived; stable for a given machine
    except Exception:
        seed = 0
    rnd = _r.Random((int(seed) ^ 0xA5A5A5A5) & 0xFFFFFFFFFFFF)
    vids = [0x046D, 0x1532, 0x1B1C, 0x045E, 0x093A, 0x30FA, 0x248A,
            0x04F2, 0x0C45, 0x1BCF, 0x25A7, 0x3938, 0x0461]
    return rnd.choice(vids), rnd.randint(0x0002, 0xFFFD)


# --- raw-input constants / structs (passthrough only) ------------------------
_RIM_TYPEMOUSE = 0
_RID_INPUT = 0x10000003
_RIDI_DEVICENAME = 0x20000007
_RIDEV_INPUTSINK = 0x00000100
_RIDEV_REMOVE = 0x00000001
_WM_INPUT = 0x00FF
_WM_QUIT = 0x0012
_HWND_MESSAGE = -3
_MOUSE_MOVE_ABSOLUTE = 0x01
_RI_L_DOWN, _RI_L_UP = 0x0001, 0x0002
_RI_R_DOWN, _RI_R_UP = 0x0004, 0x0008
_RI_M_DOWN, _RI_M_UP = 0x0010, 0x0020
_RI_B4_DOWN, _RI_B4_UP = 0x0040, 0x0080
_RI_B5_DOWN, _RI_B5_UP = 0x0100, 0x0200
_RI_WHEEL = 0x0400


class _RAWINPUTHEADER(ctypes.Structure):
    _fields_ = [("dwType", _wt.DWORD), ("dwSize", _wt.DWORD),
                ("hDevice", _wt.HANDLE), ("wParam", _wt.WPARAM)]


class _RAWMOUSE_BUTTONS(ctypes.Structure):
    _fields_ = [("usButtonFlags", _wt.USHORT), ("usButtonData", ctypes.c_short)]


class _RAWMOUSE_U(ctypes.Union):
    _fields_ = [("ulButtons", _wt.ULONG), ("btn", _RAWMOUSE_BUTTONS)]


class _RAWMOUSE(ctypes.Structure):
    _fields_ = [("usFlags", _wt.USHORT), ("u", _RAWMOUSE_U),
                ("ulRawButtons", _wt.ULONG),
                ("lLastX", ctypes.c_long), ("lLastY", ctypes.c_long),
                ("ulExtraInformation", _wt.ULONG)]


class _RAWINPUT(ctypes.Structure):
    _fields_ = [("header", _RAWINPUTHEADER), ("mouse", _RAWMOUSE)]


class _RAWINPUTDEVICE(ctypes.Structure):
    _fields_ = [("usUsagePage", _wt.USHORT), ("usUsage", _wt.USHORT),
                ("dwFlags", _wt.DWORD), ("hwndTarget", _wt.HWND)]


class _WNDCLASS(ctypes.Structure):
    _fields_ = [("style", _wt.UINT), ("lpfnWndProc", ctypes.c_void_p),
                ("cbClsExtra", ctypes.c_int), ("cbWndExtra", ctypes.c_int),
                ("hInstance", _wt.HINSTANCE), ("hIcon", _wt.HANDLE),
                ("hCursor", _wt.HANDLE), ("hbrBackground", _wt.HANDLE),
                ("lpszMenuName", _wt.LPCWSTR), ("lpszClassName", _wt.LPCWSTR)]


_WNDPROC_TYPE = ctypes.WINFUNCTYPE(ctypes.c_longlong, _wt.HWND, _wt.UINT,
                                   _wt.WPARAM, _wt.LPARAM)


class ClarityAimRelay(threading.Thread):
    """Captures physical-mouse raw HID deltas + buttons in a message-loop thread
    so they can be re-emitted through the single virtual device. Skips our own
    virtual mouse (by VID/PID device path) to avoid a feedback loop."""

    def __init__(self, vid: int, pid: int, log=None):
        super().__init__(daemon=True)
        self._log = log if callable(log) else print
        self._match = f"VID_{vid & 0xFFFF:04X}&PID_{pid & 0xFFFF:04X}"
        self._lock = threading.Lock()
        self._dx = 0
        self._dy = 0
        self._wheel = 0
        self._buttons = 0
        self._running = True
        self._tid = None
        self._hwnd = None
        self._ignore = {}          # hDevice -> True if it's our virtual mouse
        self._wndproc_ref = None   # keep the callback alive

    def consume(self):
        with self._lock:
            dx, dy, w, b = self._dx, self._dy, self._wheel, self._buttons
            self._dx = self._dy = self._wheel = 0
        return dx, dy, b, w

    def stop(self):
        self._running = False
        if self._tid:
            try:
                ctypes.windll.user32.PostThreadMessageW(self._tid, _WM_QUIT, 0, 0)
            except Exception:
                pass

    def _device_name(self, hdevice) -> str:
        u32 = ctypes.windll.user32
        size = _wt.UINT(0)
        u32.GetRawInputDeviceInfoW(hdevice, _RIDI_DEVICENAME, None, ctypes.byref(size))
        if not size.value:
            return ""
        buf = ctypes.create_unicode_buffer(size.value + 1)
        u32.GetRawInputDeviceInfoW(hdevice, _RIDI_DEVICENAME, buf, ctypes.byref(size))
        return buf.value or ""

    def _is_ours(self, hdevice) -> bool:
        key = int(hdevice) if hdevice else 0
        if key == 0:
            return True            # injected/synthetic (null device) - ignore
        cached = self._ignore.get(key)
        if cached is not None:
            return cached
        ours = self._match in self._device_name(hdevice).upper()
        self._ignore[key] = ours
        return ours

    def _on_input(self, lparam):
        u32 = ctypes.windll.user32
        buf = (ctypes.c_byte * ctypes.sizeof(_RAWINPUT))()
        size = _wt.UINT(ctypes.sizeof(_RAWINPUT))
        got = u32.GetRawInputData(_wt.HANDLE(lparam), _RID_INPUT,
                                  ctypes.byref(buf), ctypes.byref(size),
                                  ctypes.sizeof(_RAWINPUTHEADER))
        if got == 0 or got == 0xFFFFFFFF:
            return
        ri = ctypes.cast(buf, ctypes.POINTER(_RAWINPUT)).contents
        if ri.header.dwType != _RIM_TYPEMOUSE:
            return
        if self._is_ours(ri.header.hDevice):
            return
        m = ri.mouse
        flags = m.u.btn.usButtonFlags
        with self._lock:
            if not (m.usFlags & _MOUSE_MOVE_ABSOLUTE):
                self._dx += int(m.lLastX)
                self._dy += int(m.lLastY)
            if flags:
                if flags & _RI_L_DOWN: self._buttons |= 0x01
                if flags & _RI_L_UP:   self._buttons &= ~0x01
                if flags & _RI_R_DOWN: self._buttons |= 0x02
                if flags & _RI_R_UP:   self._buttons &= ~0x02
                if flags & _RI_M_DOWN: self._buttons |= 0x04
                if flags & _RI_M_UP:   self._buttons &= ~0x04
                if flags & _RI_B4_DOWN: self._buttons |= 0x08
                if flags & _RI_B4_UP:   self._buttons &= ~0x08
                if flags & _RI_B5_DOWN: self._buttons |= 0x10
                if flags & _RI_B5_UP:   self._buttons &= ~0x10
                if flags & _RI_WHEEL:
                    self._wheel += int(m.u.btn.usButtonData / 120)

    def run(self):
        u32 = ctypes.windll.user32
        k32 = ctypes.windll.kernel32
        u32.GetRawInputData.argtypes = [_wt.HANDLE, _wt.UINT, ctypes.c_void_p,
                                        ctypes.POINTER(_wt.UINT), _wt.UINT]
        u32.GetRawInputData.restype = _wt.UINT
        # Set full 64-bit-safe signatures - without these ctypes defaults return/
        # arg types to c_int and truncates or overflows HWND/WPARAM/LPARAM values
        # (the wndproc callback would raise OverflowError on every message).
        k32.GetModuleHandleW.argtypes = [_wt.LPCWSTR]
        k32.GetModuleHandleW.restype = _wt.HMODULE
        u32.DefWindowProcW.argtypes = [_wt.HWND, _wt.UINT, _wt.WPARAM, _wt.LPARAM]
        u32.DefWindowProcW.restype = _wt.LPARAM       # LRESULT (LONG_PTR)
        u32.CreateWindowExW.restype = _wt.HWND
        u32.CreateWindowExW.argtypes = [
            _wt.DWORD, _wt.LPCWSTR, _wt.LPCWSTR, _wt.DWORD,
            ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
            _wt.HWND, _wt.HMENU, _wt.HINSTANCE, ctypes.c_void_p]
        u32.DestroyWindow.argtypes = [_wt.HWND]
        self._tid = k32.GetCurrentThreadId()
        hinst = k32.GetModuleHandleW(None)

        def _proc(hWnd, msg, wParam, lParam):
            return u32.DefWindowProcW(hWnd, msg, wParam, lParam)
        self._wndproc_ref = _WNDPROC_TYPE(_proc)

        cls_name = "ClarityAimRawInput"
        wc = _WNDCLASS()
        wc.lpfnWndProc = ctypes.cast(self._wndproc_ref, ctypes.c_void_p)
        wc.hInstance = hinst
        wc.lpszClassName = cls_name
        u32.RegisterClassW(ctypes.byref(wc))
        self._hwnd = u32.CreateWindowExW(0, cls_name, cls_name, 0, 0, 0, 0, 0,
                                         _wt.HWND(_HWND_MESSAGE), None, hinst, None)
        if not self._hwnd:
            self._log("[ClarityAim] relay ERROR: CreateWindow failed - passthrough off")
            return
        rid = _RAWINPUTDEVICE(0x01, 0x02, _RIDEV_INPUTSINK, _wt.HWND(self._hwnd))
        if not u32.RegisterRawInputDevices(ctypes.byref(rid), 1, ctypes.sizeof(rid)):
            self._log("[ClarityAim] relay ERROR: RegisterRawInputDevices failed - "
                      "passthrough off")
            u32.DestroyWindow(self._hwnd)
            return
        self._log("[ClarityAim] relay: capturing physical mouse via raw input "
                  f"(ignoring our own {self._match})")
        msg = _wt.MSG()
        while self._running:
            r = u32.GetMessageW(ctypes.byref(msg), 0, 0, 0)
            if r == 0 or r == -1:
                break
            if msg.message == _WM_INPUT:
                try:
                    self._on_input(msg.lParam)
                except Exception:
                    pass
            u32.TranslateMessage(ctypes.byref(msg))
            u32.DispatchMessageW(ctypes.byref(msg))
        try:
            rid_r = _RAWINPUTDEVICE(0x01, 0x02, _RIDEV_REMOVE, None)
            u32.RegisterRawInputDevices(ctypes.byref(rid_r), 1, ctypes.sizeof(rid_r))
        except Exception:
            pass
        if self._hwnd:
            u32.DestroyWindow(self._hwnd)
        self._log("[ClarityAim] relay stopped")


class ClarityAimBackend(InputBackend):
    def __init__(self, cfg: "Config", log=None):
        self._log = log if callable(log) else print
        self._dll = None
        self._dll_path = ""
        self._server = None
        self._bus = None
        self._dev = None
        self._buttons = 0          # AI/trigger button bitfield we emit
        self._btn_release = {}     # bit -> perf_counter deadline (pump releases)
        self._accx = 0.0
        self._accy = 0.0
        self._lock = threading.Lock()
        self._closed = False
        # Passthrough is always on: without it the game binds to the virtual
        # mouse and ignores the physical one (player can't move). The dll name is
        # fixed; the vid/pid are randomized per machine so no two installs share
        # the same USB signature (anticheat can't fingerprint one fixed device).
        self._passthrough = True
        self._vid, self._pid = _ca_stable_vidpid()
        self._relay = None
        self._pump = None
        self._pump_run = False
        # health / logging counters (single-threaded emit, no lock needed)
        self._emit_ok = 0
        self._emit_fail = 0
        self._emit_exc = 0
        self._first_ok_logged = False
        self._status_ts = time.perf_counter()
        self._status_ok_mark = 0
        dll_name = "hc.dll"
        self._log(f"[ClarityAim] init start (passthrough={'ON' if self._passthrough else 'off'})")
        try:
            self._init_dll(dll_name)
            self._init_device()
            if self._passthrough:
                self._start_passthrough()
            atexit.register(self.reset)
            self._log(f"[ClarityAim] READY - dll={os.path.basename(self._dll_path)} "
                      f"vid={self._vid:04X} pid={self._pid:04X}")
            if self._passthrough:
                self._log("[ClarityAim] mode: PASSTHROUGH - your real mouse is captured "
                          "and merged with AI aim through the one virtual mouse; "
                          "hide your real mouse from the game with HidHide.")
            else:
                self._log("[ClarityAim] mode: inject-only - your real mouse reaches the "
                          "game normally; AI aim is added through the virtual mouse.")
        except Exception as e:
            self._log(f"[ClarityAim] INIT FAILED - {e}")
            self._log("[ClarityAim] backend is inactive; pick 'sendinput' if you "
                      "don't need ClarityAim, or fix the above and restart the loop.")
            self._teardown()

    def _init_dll(self, dll_name):
        path = _ca_find_dll(dll_name)
        if not path:
            raise RuntimeError(
                f"{dll_name} not found next to Clarity.exe. Run "
                "ClarityAim_installer.bat to set up the ClarityAim method.")
        self._dll_path = path
        self._log(f"[ClarityAim] loading DLL: {path}")
        try:
            os.add_dll_directory(os.path.dirname(path))
        except Exception:
            pass
        try:
            d = ctypes.WinDLL(path)
        except Exception as e:
            raise RuntimeError(f"could not load {os.path.basename(path)} ({e}); "
                               "the 64-bit build is required")
        for _fn in ("NewUSBServer", "CloseUSBServer", "CreateUSBBus", "RemoveUSBBus",
                    "CreateMouseDevice", "SetMouseDeviceState", "RemoveMouseDevice"):
            if not hasattr(d, _fn):
                raise RuntimeError(f"{os.path.basename(path)} is missing export "
                                   f"'{_fn}' (wrong or outdated hc.dll)")
        d.NewUSBServer.argtypes = [ctypes.POINTER(_CAServerConfig),
                                   ctypes.POINTER(ctypes.c_uint64), ctypes.c_void_p]
        d.NewUSBServer.restype = ctypes.c_uint8
        d.CloseUSBServer.argtypes = [ctypes.c_uint64]
        d.CloseUSBServer.restype = ctypes.c_uint8
        d.CreateUSBBus.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint32)]
        d.CreateUSBBus.restype = ctypes.c_uint8
        d.RemoveUSBBus.argtypes = [ctypes.c_uint64, ctypes.c_uint32]
        d.RemoveUSBBus.restype = ctypes.c_uint8
        d.CreateMouseDevice.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64),
                                        ctypes.c_uint32, ctypes.c_uint8,
                                        ctypes.c_uint16, ctypes.c_uint16]
        d.CreateMouseDevice.restype = ctypes.c_uint8
        d.SetMouseDeviceState.argtypes = [ctypes.c_uint64, _CAMouseState]
        d.SetMouseDeviceState.restype = ctypes.c_uint8
        d.RemoveMouseDevice.argtypes = [ctypes.c_uint64]
        d.RemoveMouseDevice.restype = ctypes.c_uint8
        self._dll = d
        self._log("[ClarityAim] DLL loaded, all exports resolved")

    def _init_device(self):
        cfg_s = _CAServerConfig(None, 30000, 5000, 1)
        server = ctypes.c_uint64(0)
        used = "3241"
        ok = self._dll.NewUSBServer(ctypes.byref(cfg_s), ctypes.byref(server), None)
        if not ok:
            self._log("[ClarityAim] port 3241 busy - retrying on 3243…")
            cfg_s.addr = b"0.0.0.0:3243"
            ok = self._dll.NewUSBServer(ctypes.byref(cfg_s), ctypes.byref(server), None)
            used = "3243"
        if not ok:
            raise RuntimeError("NewUSBServer failed on 3241 and 3243; a previous "
                               "server is still running (a reboot clears it)")
        self._server = server.value
        self._log(f"[ClarityAim] USB server up on port {used}")
        bus = ctypes.c_uint32(0)
        if not self._dll.CreateUSBBus(self._server, ctypes.byref(bus)):
            raise RuntimeError("CreateUSBBus failed; the virtual USB host controller "
                               "isn't responding (driver installed and rebooted?)")
        self._bus = bus.value
        self._log(f"[ClarityAim] USB bus created (id={self._bus})")
        dev = ctypes.c_uint64(0)
        if not self._dll.CreateMouseDevice(self._server, ctypes.byref(dev), self._bus,
                                           1, self._vid, self._pid):
            raise RuntimeError("CreateMouseDevice failed; the ClarityAim driver "
                               "isn't installed. Run ClarityAim_installer.bat, "
                               "then REBOOT.")
        self._dev = dev.value
        self._log("[ClarityAim] virtual mouse created - waiting 1.5s for Windows to "
                  "enumerate it…")
        time.sleep(1.5)            # let Windows enumerate the virtual HID mouse
        self._log("[ClarityAim] virtual mouse enumerated")

    def _emit(self, dx, dy, buttons, wheel=0):
        if self._dev is None:
            return False
        st = _CAMouseState(
            Buttons=buttons & 0xFF,
            DX=max(-32767, min(32767, int(dx))),
            DY=max(-32767, min(32767, int(dy))),
            Wheel=max(-32767, min(32767, int(wheel))),
            Pan=0)
        try:
            ret = self._dll.SetMouseDeviceState(self._dev, st)
        except Exception as e:
            self._emit_exc += 1
            if self._emit_exc <= 3 or self._emit_exc % 1000 == 0:
                self._log(f"[ClarityAim] emit EXCEPTION (#{self._emit_exc}): {e}")
            return False
        if ret:
            self._emit_ok += 1
            if not self._first_ok_logged:
                self._first_ok_logged = True
                self._log("[ClarityAim] first movement injected OK - device is live")
            return True
        self._emit_fail += 1
        if self._emit_fail <= 3 or self._emit_fail % 1000 == 0:
            self._log(f"[ClarityAim] SetMouseDeviceState returned FAIL (#{self._emit_fail}) "
                      "- device detached or driver stopped?")
        return False

    def _status(self):
        """Throttled health line (~every 3s) so the log shows it is alive."""
        now = time.perf_counter()
        dt = now - self._status_ts
        if dt < 3.0:
            return
        rate = (self._emit_ok - self._status_ok_mark) / dt if dt > 0 else 0.0
        self._status_ok_mark = self._emit_ok
        self._status_ts = now
        extra = ""
        if self._passthrough and self._relay is not None:
            extra = f" relay={'alive' if self._relay.is_alive() else 'DEAD'}"
        self._log(f"[ClarityAim] status: {rate:.0f} emits/s ok={self._emit_ok} "
                  f"fail={self._emit_fail} exc={self._emit_exc}{extra}")

    def move(self, dx: int, dy: int) -> None:
        if self._dev is None:
            return
        if self._passthrough:
            # single-writer model: hand AI deltas to the 1 kHz pump thread
            with self._lock:
                self._accx += dx
                self._accy += dy
            return
        with self._lock:
            self._accx += dx
            self._accy += dy
            idx = int(self._accx)
            idy = int(self._accy)
            self._accx -= idx
            self._accy -= idy
            btn = self._buttons
        if idx or idy:
            self._emit(idx, idy, btn)
            self._status()

    def click(self, button: str = "left") -> None:
        """Fire-and-forget: never blocks the caller. The old version slept
        18 ms on the runtime thread per shot, freezing the whole aim loop."""
        if self._dev is None:
            return
        bit = _CA_BTN.get(button, 0x01)
        if self._passthrough:
            # the 1 kHz pump emits the press and releases it at the deadline
            with self._lock:
                self._buttons |= bit
                self._btn_release[bit] = time.perf_counter() + 0.018
            return
        threading.Thread(target=self._click_direct, args=(bit,), daemon=True).start()

    def _click_direct(self, bit):
        with self._lock:
            self._buttons |= bit
            btn = self._buttons
        self._emit(0, 0, btn)
        time.sleep(0.018)           # hold long enough for the game to sample down
        with self._lock:
            self._buttons &= ~bit
            btn = self._buttons
        self._emit(0, 0, btn)

    def _start_passthrough(self):
        try:
            ctypes.windll.winmm.timeBeginPeriod(1)   # 1 ms sleep granularity
        except Exception:
            pass
        self._relay = ClarityAimRelay(self._vid, self._pid, log=self._log)
        self._relay.start()
        self._pump_run = True
        self._pump = threading.Thread(target=self._pump_loop, daemon=True)
        self._pump.start()
        self._log("[ClarityAim] passthrough: relay + 1 kHz merge pump started")

    def _pump_loop(self):
        period = 0.001
        last_btn = -1
        while self._pump_run:
            t0 = time.perf_counter()
            pdx, pdy, pbtn, pwheel = self._relay.consume() if self._relay else (0, 0, 0, 0)
            with self._lock:
                self._accx += pdx
                self._accy += pdy
                idx = int(self._accx)
                idy = int(self._accy)
                self._accx -= idx
                self._accy -= idy
                if self._btn_release:          # release scheduled click bits
                    now = time.perf_counter()
                    for b in [b for b, t in self._btn_release.items() if now >= t]:
                        self._buttons &= ~b
                        del self._btn_release[b]
                buttons = (pbtn | self._buttons) & 0xFF
            if idx or idy or pwheel or buttons != last_btn:
                self._emit(idx, idy, buttons, pwheel)
                last_btn = buttons
            self._status()
            dt = time.perf_counter() - t0
            if dt < period:
                time.sleep(period - dt)

    def reset(self) -> None:
        self._teardown()

    def _teardown(self):
        if self._closed:
            return
        self._closed = True
        self._pump_run = False
        try:
            if self._pump and self._pump.is_alive():
                self._pump.join(timeout=0.5)
        except Exception:
            pass
        if self._relay:
            try:
                self._relay.stop()
            except Exception:
                pass
        if self._passthrough:
            try:
                ctypes.windll.winmm.timeEndPeriod(1)
            except Exception:
                pass
        d = self._dll
        try:
            if d and self._dev is not None:
                d.RemoveMouseDevice(self._dev)
        except Exception:
            pass
        try:
            if d and self._server is not None and self._bus is not None:
                d.RemoveUSBBus(self._server, self._bus)
        except Exception:
            pass
        try:
            if d and self._server is not None:
                d.CloseUSBServer(self._server)
        except Exception:
            pass
        self._dev = self._bus = self._server = None
        self._log("[ClarityAim] closed (device + server torn down)")

    def is_available(self) -> bool:
        return self._dev is not None


BACKENDS = {
    "sendinput": SendInputBackend,
    "ds4_rewasd": DS4RewasdBackend,
    "makcu": MakcuBackend,
    "arduino": ArduinoBackend,
    "rp2040": RP2040Backend,
    "clarityaim": ClarityAimBackend,
}


def create_input_backend(name: str, cfg: Config, log=None) -> InputBackend:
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
    if name == "clarityaim":
        return cls(cfg, log=log)
    return cls()

# -----------------------------------------------------------------------------
# CORE
# -----------------------------------------------------------------------------

class Capture:
    def __init__(self, fov_size: int = 320, backend: str = "mss"):
        self.fov_size = fov_size
        self.backend = backend
        self._cap = None
        self._screen = None       # cached (w, h) - GetSystemMetrics once, not per frame
        self._region = None       # cached capture rect, rebuilt only on fov change
        self._init()
        self._update_region()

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
                _console_alert("CLARITY - SLOW CAPTURE FALLBACK (mss)", [
                    "bettercam (DXGI) capture failed and the loop fell back to mss.",
                    "mss is 3-5x SLOWER - expect a big detection-FPS drop.",
                    "",
                    f"Error: {e}",
                    "",
                    "Fix: update GPU drivers / run the game in borderless windowed,",
                    "then restart Clarity.",
                ])
                import mss
                self.backend = "mss"
                self._cap = mss.mss()

    def _update_region(self):
        if self._screen is None:
            user32 = ctypes.windll.user32
            self._screen = (user32.GetSystemMetrics(0), user32.GetSystemMetrics(1))
        cx = self._screen[0] // 2
        cy = self._screen[1] // 2
        half = self.fov_size // 2
        self._region = (cx - half, cy - half, cx + half, cy + half)

    def get_region(self) -> Tuple[int, int, int, int]:
        return self._region

    def capture(self):
        try:
            if self.backend == "mss":
                left, top, right, bottom = self._region
                sct_img = self._cap.grab({"left": left, "top": top, "width": right - left, "height": bottom - top})
                if sct_img is None:
                    return None
                np = _lazy_np()
                return np.asarray(sct_img)[:, :, :3]
            elif self.backend == "bettercam":
                # bettercam's one-shot grab: returns a BGR ndarray for the given
                # screen region, or None if the frame hasn't changed since the
                # last grab. (There is no get_frame(size) method.)
                frame = self._cap.grab(region=self._region)
                if frame is None:
                    return None
                return frame[:, :, :3]
        except Exception as e:
            print(f"[Capture] Error: {e}")
            return None
        return None

    def update_fov(self, size: int):
        size = int(size)
        if size != self.fov_size:          # compare-and-skip: no per-frame churn
            self.fov_size = size
            self._update_region()

    def close(self):
        if self._cap:
            try:
                if self.backend == "bettercam":
                    self._cap.release()
                elif self.backend == "mss":
                    self._cap.close()
            except Exception:
                pass
            self._cap = None


class CaptureWorker(threading.Thread):
    """Grabs frames on its own thread so screen capture overlaps GPU inference:
    the aim loop always consumes the newest frame instead of blocking on the
    next grab. Publishes (seq, frame) under a condition variable; the consumer
    waits for a new seq, so there is no polling and no frame pacing in the
    inference loop itself. Capture rate is paced here to cfg.capture_fps."""

    def __init__(self, capture: Capture, cfg: "ConfigManager"):
        super().__init__(daemon=True)
        self._capture = capture
        self._cfg = cfg
        self._cond = threading.Condition()
        self._frame = None
        self._seq = 0
        self._stop_event = threading.Event()

    def run(self):
        while not self._stop_event.is_set():
            t0 = time.perf_counter()
            try:
                c = self._cfg.get()
                self._capture.update_fov(c.fov_size)
                frame = self._capture.capture()
            except Exception:
                time.sleep(0.002)
                continue
            if frame is None:
                # bettercam: no new frame since last grab - retry quickly
                # (1 ms timer granularity is active while the runtime runs)
                time.sleep(0.0005)
                continue
            with self._cond:
                self._frame = frame
                self._seq += 1
                self._cond.notify_all()
            # pace to the configured capture rate
            ft = 1.0 / max(1, c.capture_fps)
            dt = time.perf_counter() - t0
            if dt < ft:
                time.sleep(ft - dt)

    def wait_frame(self, last_seq: int, timeout: float = 0.5):
        """Block until a frame newer than last_seq is published (or timeout)."""
        with self._cond:
            if self._seq == last_seq:
                self._cond.wait(timeout)
            return self._seq, self._frame

    def stop(self):
        self._stop_event.set()
        with self._cond:
            self._cond.notify_all()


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
        np = _lazy_np()

        # Decrypt model in memory
        model_data = decrypt_model_file(self.model_path)

        # Provider chain: DirectML on the BEST adapter (most dedicated VRAM -
        # device 0 is often the iGPU on multi-GPU machines), the other DXGI
        # ordinals as fallback, then CPU.
        _avail = ort.get_available_providers()
        _attempts = []
        if "DmlExecutionProvider" in _avail:
            _dml_id, _dml_name = _pick_dml_adapter()
            print(f"[Inference] DirectML adapter pick: #{_dml_id} {_dml_name}")
            _attempts.append([("DmlExecutionProvider", {"device_id": _dml_id})])
            for _alt in (0, 1):
                if _alt != _dml_id:
                    _attempts.append([("DmlExecutionProvider", {"device_id": _alt})])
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

        # CPU fallback = a 10-50x inference slowdown. Shout about it: GUI log,
        # stdout, AND a real console pop-up (the ship build has no console).
        try:
            _active = self.session.get_providers()[0]
        except Exception:
            _active = "?"
        if _active == "CPUExecutionProvider":
            print("[Inference] WARNING: running on CPU - GPU/DirectML unavailable, expect very low FPS")
            _console_alert("CLARITY - CPU INFERENCE FALLBACK (SLOW)", [
                "DirectML GPU acceleration is NOT active - the model is running",
                "on your CPU. Expect very low detection FPS (5-20 instead of 100+).",
                "",
                "Likely causes: missing/outdated GPU driver, or",
                "onnxruntime-directml not installed correctly.",
                "",
                "Fix the GPU path and restart Clarity for full speed.",
            ])

        self.input_name = self.session.get_inputs()[0].name
        _inp_shape = self.session.get_inputs()[0].shape
        self.model_h = _inp_shape[2] if isinstance(_inp_shape[2], int) and _inp_shape[2] > 0 else self.input_size
        self.model_w = _inp_shape[3] if isinstance(_inp_shape[3], int) and _inp_shape[3] > 0 else self.input_size

        # Warmup: the first DML/CPU runs compile shaders/kernels and allocate
        # workspaces. Doing it here avoids aim hitches on the first live frames.
        self._img_buf = np.zeros((1, 3, self.model_h, self.model_w), dtype=np.float32)
        _t0 = time.perf_counter()
        for _ in range(3):
            self.session.run(None, {self.input_name: self._img_buf})
        print(f"[Inference] warmup: 3 runs in {(time.perf_counter() - _t0) * 1000:.0f} ms")
        self._img_buf = np.empty((1, 3, self.model_h, self.model_w), dtype=np.float32)

    def preprocess(self, frame):
        h, w = frame.shape[:2]
        if h == self.model_h and w == self.model_w:
            # Fast path: the runtime auto-matches capture size to the model
            # input, so resize + letterbox are no-ops - skip them. Fuse
            # BGR->RGB + /255 straight into the CHW float32 buffer: 3 strided
            # writes instead of 5 full-frame passes (resize, border, cvtColor,
            # astype/divide, transpose-copy).
            np = _lazy_np()
            inv = np.float32(1.0 / 255.0)
            out = self._img_buf[0]
            np.multiply(frame[:, :, 2], inv, out=out[0])   # R
            np.multiply(frame[:, :, 1], inv, out=out[1])   # G
            np.multiply(frame[:, :, 0], inv, out=out[2])   # B
            return self._img_buf
        # General path (capture size != model input): letterbox as before.
        cv2 = _lazy_cv2()
        np = _lazy_np()
        scale = min(self.model_h / h, self.model_w / w)
        new_h, new_w = int(h * scale), int(w * scale)
        pad_h = self.model_h - new_h
        pad_w = self.model_w - new_w
        resized = cv2.resize(frame, (new_w, new_h), interpolation=cv2.INTER_LINEAR)
        padded = cv2.copyMakeBorder(resized, 0, pad_h, 0, pad_w, cv2.BORDER_CONSTANT, value=(114, 114, 114))
        rgb = cv2.cvtColor(padded, cv2.COLOR_BGR2RGB)
        normalized = rgb.astype(np.float32) / 255.0
        self._img_buf[0] = normalized.transpose(2, 0, 1)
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


def _nms_cv2(dets_np, iou_threshold, conf_threshold, maxdet=100):
    """Greedy IoU NMS via cv2.dnn.NMSBoxes (C++) - same suppression policy as
    the old pure-Python loop (class-agnostic, best-confidence-first), but
    ~10-50x faster and with no per-element Python float() conversion.
    dets_np: [N, 6] xyxy + conf + cls. Returns list-of-lists, conf-desc."""
    cv2 = _lazy_cv2()
    np = _lazy_np()
    n = len(dets_np)
    if n == 0:
        return []
    boxes = np.empty((n, 4), dtype=np.float32)   # NMSBoxes wants [x, y, w, h]
    boxes[:, 0] = dets_np[:, 0]
    boxes[:, 1] = dets_np[:, 1]
    boxes[:, 2] = dets_np[:, 2] - dets_np[:, 0]
    boxes[:, 3] = dets_np[:, 3] - dets_np[:, 1]
    scores = dets_np[:, 4].astype(np.float32)
    idxs = cv2.dnn.NMSBoxes(boxes, scores, float(conf_threshold), float(iou_threshold))
    if idxs is None or len(idxs) == 0:
        return []
    idxs = np.asarray(idxs).flatten()[:maxdet]   # NMSBoxes returns conf-desc
    return [[float(dets_np[i, 0]), float(dets_np[i, 1]), float(dets_np[i, 2]),
             float(dets_np[i, 3]), float(dets_np[i, 4]), int(dets_np[i, 5])]
            for i in idxs]


def _postprocess_native(detections, conf_threshold, iou_threshold):
    """Input [1, N, 6] -> xyxy + conf + class_id."""
    if detections.ndim == 3:
        detections = detections[0]
    mask = detections[:, 4] >= conf_threshold
    dets = detections[mask]
    if len(dets) == 0:
        return []
    return _nms_cv2(dets, iou_threshold, conf_threshold)


def _postprocess_raw_yolo(output, conf_threshold, iou_threshold, maxdet=100):
    """Input [1, 4+nc, anchors] -> xywh center + class scores."""
    np = _lazy_np()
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
    # Cap to the top 300 by confidence BEFORE NMS so crowded frames don't
    # flood suppression with thousands of candidates (vectorized, no sort).
    if len(cf) > 300:
        top = np.argpartition(cf, -300)[-300:]
        bx, cf, ci = bx[top], cf[top], ci[top]
    dets = np.empty((len(cf), 6), dtype=np.float32)
    dets[:, 0] = bx[:, 0] - bx[:, 2] / 2
    dets[:, 1] = bx[:, 1] - bx[:, 3] / 2
    dets[:, 2] = bx[:, 0] + bx[:, 2] / 2
    dets[:, 3] = bx[:, 1] + bx[:, 3] / 2
    dets[:, 4] = cf
    dets[:, 5] = ci
    return _nms_cv2(dets, iou_threshold, conf_threshold, maxdet)


def postprocess(detections, conf_threshold: float = 0.4, iou_threshold: float = 0.45):
    np = _lazy_np()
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


def _hex_to_bgr(value: str, default=(232, 0, 107)):
    """'#6B00E8' -> (232, 0, 107) BGR tuple for OpenCV."""
    try:
        h = str(value).lstrip("#")
        r, g, b = int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)
        return (b, g, r)
    except Exception:
        return default


def annotate_frame(frame, center_x: float, center_y: float, fov: float,
                   target, detections, c: "Config"):
    """Neural Network Viewer feed: boxes + confidence + locked-target dot.

    FOV circle / crosshair / tracers are drawn on the main-display ESP
    overlay by the GUI, not in this preview."""
    cv2 = _lazy_cv2()
    annotated = frame.copy()

    if getattr(c, "draw_boxes", True):
        col = _hex_to_bgr(getattr(c, "boxes_color", "#6B00E8"))
        corner = getattr(c, "boxes_corner", False)
        outlines = getattr(c, "boxes_outlines", False)
        for det in detections:
            x1, y1, x2, y2, conf, cls_id = det
            ix1, iy1, ix2, iy2 = int(x1), int(y1), int(x2), int(y2)
            dcol = col if target is not None and det is target else (160, 160, 160)
            if corner:
                seg = int(0.25 * min(ix2 - ix1, iy2 - iy1))
                pts = [((ix1, iy1), (ix1 + seg, iy1), (ix1, iy1 + seg)),
                       ((ix2, iy1), (ix2 - seg, iy1), (ix2, iy1 + seg)),
                       ((ix1, iy2), (ix1 + seg, iy2), (ix1, iy2 - seg)),
                       ((ix2, iy2), (ix2 - seg, iy2), (ix2, iy2 - seg))]
                for cpt, hpt, vpt in pts:
                    if outlines:
                        cv2.line(annotated, cpt, hpt, (0, 0, 0), 3)
                        cv2.line(annotated, cpt, vpt, (0, 0, 0), 3)
                    cv2.line(annotated, cpt, hpt, dcol, 1)
                    cv2.line(annotated, cpt, vpt, dcol, 1)
            else:
                if outlines:
                    cv2.rectangle(annotated, (ix1, iy1), (ix2, iy2), (0, 0, 0), 3)
                cv2.rectangle(annotated, (ix1, iy1), (ix2, iy2), dcol, 1)
            cv2.putText(annotated, f"{conf:.2f}", (ix1, max(iy1 - 5, 10)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.4, dcol, 1)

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


# Virtual-key codes for the common hotkey names, so the per-frame hotkey check
# can use GetAsyncKeyState (same zero-dependency path as the mouse buttons)
# instead of the `keyboard` library. keyboard.is_pressed relies on a global
# low-level hook that detours EVERY system keystroke through Python and takes
# library locks on each call - fine as a fallback, bad in a 240 fps hot loop.
_VK_KEY_NAMES = {
    "caps lock": 0x14, "capslock": 0x14,
    "shift": 0x10, "left shift": 0xA0, "right shift": 0xA1, "lshift": 0xA0, "rshift": 0xA1,
    "ctrl": 0x11, "control": 0x11, "left ctrl": 0xA2, "right ctrl": 0xA3,
    "alt": 0x12, "left alt": 0xA4, "right alt": 0xA5,
    "space": 0x20, "tab": 0x09, "enter": 0x0D, "return": 0x0D,
    "escape": 0x1B, "esc": 0x1B, "backspace": 0x08,
    "insert": 0x2D, "delete": 0x2E, "home": 0x24, "end": 0x23,
    "page up": 0x21, "page down": 0x22,
    "up": 0x26, "down": 0x28, "left": 0x25, "right": 0x27,
    **{f"f{i}": 0x6F + i for i in range(1, 13)},
    **{str(d): 0x30 + d for d in range(10)},
    **{chr(c): c - 32 for c in range(ord("a"), ord("z") + 1)},  # VK_A..VK_Z == ASCII upper
}


def key_held(key_name: str) -> bool:
    name = str(key_name).strip().lower()
    vk = _VK_KEY_NAMES.get(name)
    if vk is None and len(name) == 1:
        # any other printable char: ask Windows for its virtual-key code
        try:
            vk = ctypes.windll.user32.VkKeyScanW(ord(name)) & 0xFF
            if vk == 0xFF:
                vk = None
        except Exception:
            vk = None
    if vk is not None:
        try:
            return bool(ctypes.windll.user32.GetAsyncKeyState(vk) & 0x8000)
        except Exception:
            return False
    # exotic key name we don't have a VK for: fall back to the keyboard lib
    if not KEYBOARD_AVAILABLE:
        return False
    try:
        if name == "capslock":          # keyboard lib canonical name
            name = "caps lock"
        return keyboard.is_pressed(name)
    except Exception:
        return False


def mouse_held(button: str = "right") -> bool:
    """Zero-dependency mouse button check via GetAsyncKeyState. Supports the
    side buttons (mouse4/mouse5 = XBUTTON1/XBUTTON2)."""
    b = str(button).lower().replace(" ", "")
    vk = {
        "left": 0x01, "leftmouse": 0x01, "mouse1": 0x01,
        "right": 0x02, "rightmouse": 0x02, "mouse2": 0x02,
        "middle": 0x04, "middlemouse": 0x04, "mouse3": 0x04,
        "mouse4": 0x05, "xbutton1": 0x05, "x1": 0x05,
        "mouse5": 0x06, "xbutton2": 0x06, "x2": 0x06,
    }.get(b)
    if vk is None:
        return False
    try:
        return bool(ctypes.windll.user32.GetAsyncKeyState(vk) & 0x8000)
    except Exception:
        return False


_MOUSE_HOTKEY_NAMES = frozenset((
    "left", "right", "middle", "leftmouse", "rightmouse", "middlemouse",
    "mouse1", "mouse2", "mouse3", "mouse4", "mouse5",
    "xbutton1", "xbutton2", "x1", "x2",
))


def hotkey_held(name: str) -> bool:
    """Keyboard keys via `keyboard`; mouse buttons (left/right/middle and the
    side buttons mouse4/mouse5) via GetAsyncKeyState."""
    n = (name or "").strip().lower()
    if not n or n == "none":
        return False
    if n.replace(" ", "") in _MOUSE_HOTKEY_NAMES:
        return mouse_held(n)
    return key_held(n)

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
        self._cap_worker = None
        self._inference = None
        self._tracker = None
        self._aim = None
        self._triggerbot = None
        self._input = None
        self._last_preview = 0.0
        self._preview_open = False
        self._timeperiod = False

    def stop(self):
        self._running.clear()

    def _log(self, msg: str):
        try:
            self.window.log_signal.emit(msg)
        except Exception:
            pass

    def run(self):
        """Guard the whole loop so nothing dies silently: any exception -
        including a failed cv2/numpy/model import - is logged to the GUI and the
        status is flipped back off, instead of the thread vanishing quietly."""
        try:
            self._run_impl()
        except Exception as e:
            import traceback
            self._log(f"[Runtime] FATAL - loop crashed: {e}")
            for _ln in traceback.format_exc().splitlines():
                self._log("[Runtime]   " + _ln)
        finally:
            try:
                self._cleanup()
            except Exception:
                pass
            try:
                self.window.runtime_finished.emit()
            except Exception:
                pass

    def _run_impl(self):
        _lazy_cv2()
        _lazy_np()
        # 1 ms sleep granularity for the WHOLE loop: without this, Windows
        # rounds every time.sleep up to ~15.6 ms, silently capping a 144/240
        # fps target at ~64 fps and turning 1 ms retries into 15 ms stalls.
        try:
            ctypes.windll.winmm.timeBeginPeriod(1)
            self._timeperiod = True
        except Exception:
            pass
        self._log("[Runtime] Initializing...")
        c = self.cfg.get()

        # Initialize components
        self._capture = Capture(c.fov_size, c.capture_backend)
        self._tracker = TargetTracker()
        self._aim = AimController()
        self._triggerbot = Triggerbot()

        try:
            import os as _os
            _mname = _os.path.basename(str(c.model_path))
            self._log(f"[Runtime] Loading model: {_mname}")
            self._inference = Inference(c.model_path, c.fov_size)
            try:
                _prov = self._inference.session.get_providers()[0]
            except Exception:
                _prov = "?"
            self._log(f"[Runtime] Model loaded: {_mname} "
                      f"(input {self._inference.model_w}x{self._inference.model_h}, {_prov})")
        except Exception as e:
            import traceback
            self._log(f"[Runtime] Failed to load model: {e}")
            for _ln in traceback.format_exc().splitlines():
                self._log("[Runtime]   " + _ln)
            return

        # Capture region auto-matches the model's native input size
        if int(c.fov_size) != int(self._inference.model_w):
            self.cfg.update(fov_size=int(self._inference.model_w))
            c = self.cfg.get()
            self._log(f"[Runtime] Capture size auto-set to model input "
                      f"({self._inference.model_w}px)")

        self._input = create_input_backend(c.input_backend, c, log=self._log)
        if not self._input.is_available():
            self._log(f"[Runtime] Input backend '{c.input_backend}' not available, falling back to SendInput")
            self._input = SendInputBackend()
        if hasattr(self._input, "_cfg"):
            self._input._cfg = self.cfg          # live DS4 sensitivity from config

        center_x = c.fov_size / 2.0
        center_y = c.fov_size / 2.0
        # Capture runs on its own thread so grabbing the next frame overlaps
        # GPU inference; the loop below always consumes the newest frame and
        # never blocks on capture. Frame pacing lives in the worker.
        self._cap_worker = CaptureWorker(self._capture, self.cfg)
        self._cap_worker.start()
        self._running.set()
        self._log("[Runtime] Loop started")
        if c.input_backend == "clarityaim":
            _pass = True                       # ClarityAim always routes the real mouse
        else:
            _pass = getattr(c, "ds4_passthrough", False)
        self._log(f"[Input] backend={type(self._input).__name__} "
                  f"available={self._input.is_available()} "
                  f"(configured '{c.input_backend}', passthrough={_pass})")
        self._log(
            f"[Config] model={_os.path.basename(str(c.model_path))} "
            f"{self._inference.model_w}x{self._inference.model_h} "
            f"conf={c.confidence_threshold:.2f} nms={c.nms_threshold:.2f} | "
            f"bone={c.aim_bone} off={c.custom_offset:.2f} | "
            f"fov(reg={c.regular_fov:.0f},ads={c.ads_fov:.0f}) "
            f"str(reg={c.regular_strength:.2f},ads={c.ads_strength:.2f}) | "
            f"smooth={c.smoothing} dz=({c.deadzone_x:.0f},{c.deadzone_y:.0f}) "
            f"micro(zone={c.micro_zone:.0f},gain={c.micro_gain:.2f}) crv={c.response_curve:.2f} | "
            f"trigger={'on' if c.trigger_enabled else 'off'} | "
            f"ds4_sens={getattr(c, 'ds4_sensitivity', 1.0):.2f}")

        _logged_shape = False
        _status_ts = time.perf_counter()
        _status_frames = 0
        _aim_log_ts = 0.0
        _err_count = 0
        _err_log_ts = 0.0
        _last_move = (0, 0)
        _stick_active = False       # were we driving the stick last frame?
        detections = []
        _last_seq = 0
        while self._running.is_set():
            try:
                c = self.cfg.get()
                center_x = c.fov_size / 2.0
                center_y = c.fov_size / 2.0
                is_ads = mouse_held("right")   # one GetAsyncKeyState per frame,
                                               # reused by every block below

                # newest frame from the capture thread (blocks until one
                # arrives - no polling, no pacing sleep in this loop)
                _seq, frame = self._cap_worker.wait_frame(_last_seq, timeout=0.5)
                if _seq == _last_seq or frame is None:
                    continue
                _last_seq = _seq

                outputs = self._inference.run(frame)
                detections = postprocess(outputs, c.confidence_threshold, c.nms_threshold)
                if not _logged_shape:
                    _logged_shape = True
                    try:
                        _sh = getattr(outputs, "shape", "?")
                        _fmt = ("native[N,6]" if (getattr(outputs, "ndim", 0) == 3
                                and outputs.shape[2] == 6) else "raw-yolo[4+nc,anchors]")
                        self._log(f"[Model] output shape={_sh} fmt={_fmt} "
                                  f"detections@first-frame={len(detections)}")
                    except Exception as _e:
                        self._log(f"[Model] output shape log failed: {_e}")

                # Map detections from model-input space into capture space, so
                # the aim math is correct for any fov_size/model size combo.
                # (square capture -> uniform letterbox scale, zero padding)
                space_w = float(c.fov_size)
                s = space_w / float(self._inference.model_w)
                if s != 1.0 and detections:
                    detections = [[d[0] * s, d[1] * s, d[2] * s, d[3] * s,
                                   d[4], d[5]] for d in detections]

                # Ignore own player (Fortnite hip-fire): drop left-of-frame detections
                if getattr(c, "ignore_own_player", False) and not is_ads:
                    detections = [d for d in detections
                                  if (d[0] + d[2]) * 0.5 >= 0.35 * space_w]

                target = self._tracker.select(detections, center_x, center_y)

                # Aim assist. In DS4 passthrough the *listener* gates assist by
                # the physical L2 trigger, so assist feeds whenever a target is
                # in view; otherwise it's gated by holding the aim hotkey.
                _ds4_pass = (getattr(c, "input_backend", "") == "ds4_rewasd"
                             and getattr(c, "ds4_passthrough", False))
                _assist_on = (target is not None and c.aim_enabled
                              and (_ds4_pass or hotkey_held(c.aim_hotkey)))

                _driving = False
                if _assist_on:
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

                    fov = c.ads_fov if is_ads else c.regular_fov
                    dist = math.hypot(target_x - center_x, target_y - center_y)

                    if dist <= fov / 2.0:
                        strength = c.ads_strength if is_ads else c.regular_strength
                        dx, dy = self._aim.compute(
                            target_x, target_y, center_x, center_y,
                            strength, c.smoothing / 100.0,
                            c.deadzone_x, c.deadzone_y,
                            c.micro_zone, c.micro_gain, c.response_curve
                        )
                        _mode = "assist"

                        _last_move = (int(round(dx)), int(round(dy)))
                        # Always send - an explicit (0,0) stops the DS4 stick the
                        # instant we're on target instead of letting it coast.
                        self._input.move(_last_move[0], _last_move[1])
                        _driving = True

                        _now = time.perf_counter()
                        if _now - _aim_log_ts >= 0.4:          # throttled, no spam
                            self._log(
                                f"[Aim:{_mode}] tgt=({target_x:.0f},{target_y:.0f}) "
                                f"err=({target_x - center_x:+.0f},{target_y - center_y:+.0f}) "
                                f"d={dist:.0f}px conf={conf:.2f} -> move="
                                f"({_last_move[0]:+d},{_last_move[1]:+d})")
                            _aim_log_ts = _now
                    else:
                        _last_move = (0, 0)

                if not _driving:
                    self._aim.reset()
                    _last_move = (0, 0)
                    if _stick_active:      # just stopped -> centre the stick now
                        self._input.move(0, 0)
                _stick_active = _driving

                # Triggerbot logic
                if target is not None:
                    on_target = (target[0] <= center_x <= target[2] and target[1] <= center_y <= target[3])
                    self._triggerbot.update(
                        on_target=on_target,
                        enabled=c.trigger_enabled,
                        held=hotkey_held(c.trigger_hotkey),
                        mode="semi",                 # single-fire only (simplified)
                        settle_s=c.trigger_settle_ms / 1000.0,   # "Delay" in the UI
                        pump_s=0.0,
                        input_backend=self._input
                    )
                else:
                    self._triggerbot.reset()

                # Feed the ESP overlay (main-display Qt overlay in the new GUI)
                _state = getattr(self.window, "overlay_state", None)
                if _state is not None:
                    _fov_now = c.ads_fov if is_ads else c.regular_fov
                    _state.publish(detections, target, _fov_now,
                                   self._capture.get_region(), space_w)

                # Overlay logic (time-throttled to c.overlay_fps)
                if c.overlay_enabled:
                    now = time.perf_counter()
                    interval = 1.0 / max(1, getattr(c, "overlay_fps", 60))
                    if now - self._last_preview >= interval:
                        self._last_preview = now
                        fov = c.ads_fov if is_ads else c.regular_fov
                        annotated = annotate_frame(
                            frame, center_x, center_y, fov,
                            target, detections, c
                        )
                        # Prefer the Qt Neural Network Viewer in the new GUI;
                        # fall back to a raw cv2 window for the legacy GUI.
                        _pv = getattr(self.window, "preview_state", None)
                        if _pv is not None:
                            try:
                                _pv.publish(annotated)
                            except Exception as e:
                                self._log(f"[Overlay] Publish error: {e}")
                        else:
                            try:
                                cv2.imshow("clarity neural viewer", annotated)
                                self._preview_open = True
                                if cv2.waitKey(1) & 0xFF == ord("q"):
                                    self._running.clear()
                            except Exception as e:
                                self._log(f"[Overlay] Error: {e}")
                elif self._preview_open:
                    try:
                        cv2.destroyWindow("clarity neural viewer")
                    except Exception:
                        pass
                    self._preview_open = False

            except Exception as e:
                # rate-limited: a persistent per-frame failure must not flood
                # the GUI thread with log signals and freeze the menu
                _err_count += 1
                _now_e = time.perf_counter()
                if _err_count <= 3 or _now_e - _err_log_ts >= 3.0:
                    self._log(f"[Runtime] Error (#{_err_count}): {e}")
                    _err_log_ts = _now_e

            # periodic full status report (fps + input + aim config + target/move)
            _status_frames += 1
            _now_st = time.perf_counter()
            if _now_st - _status_ts >= 3.0:
                _held = hotkey_held(c.aim_hotkey)
                self._log(
                    f"[Status] {_status_frames / (_now_st - _status_ts):.0f}fps "
                    f"in={c.input_backend} aim={'ON' if c.aim_enabled else 'off'} "
                    f"hk={c.aim_hotkey} held={'Y' if _held else 'n'} ads={'Y' if is_ads else 'n'} "
                    f"fov={(c.ads_fov if is_ads else c.regular_fov):.0f} "
                    f"str={(c.ads_strength if is_ads else c.regular_strength):.2f} "
                    f"smooth={c.smoothing} dz=({c.deadzone_x:.0f},{c.deadzone_y:.0f}) "
                    f"crv={c.response_curve:.2f} tgts={len(detections)} lastmove={_last_move}")
                _status_ts = _now_st
                _status_frames = 0

        try:
            cv2.destroyWindow("clarity neural viewer")
        except Exception:
            pass

        self._log("[Runtime] Loop stopped")

    def _cleanup(self):
        if self._cap_worker:
            self._cap_worker.stop()
            if self._cap_worker.is_alive():
                self._cap_worker.join(timeout=1.0)
            self._cap_worker = None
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
        if self._timeperiod:
            try:
                ctypes.windll.winmm.timeEndPeriod(1)
            except Exception:
                pass
            self._timeperiod = False

# -----------------------------------------------------------------------------
# ENTRY POINT
# -----------------------------------------------------------------------------

def main():
    # Auth placeholder
    auth = AuthClient("", "", "")
    # In real product: prompt for key and call auth.login(key)
    # For now, auto-pass for development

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
