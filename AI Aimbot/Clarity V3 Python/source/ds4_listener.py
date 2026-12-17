#!/usr/bin/env python3
"""
ds4_listener.py — UDP -> virtual DualShock 4 bridge for clarity's ds4_rewasd
input backend.

Receives clarity's aim packets ("x,y,wheel" ASCII, x/y in -1..1) and drives
the right stick of a virtual DS4 controller (vgamepad / ViGEmBus). The game
then sees genuine controller input and applies its own native aim assist.

Started automatically by the GUI when input_backend == ds4_rewasd and the IP
is localhost. Can also run standalone (e.g. on a second PC):

    python ds4_listener.py [--port 12345]

Requires the ViGEmBus driver (free, Nefarius). reWASD is optional — it sees
the virtual DS4 like any controller and can remap it further.
"""
from __future__ import annotations

import socket
import sys
import threading
import time

STICK_MAX = 32767          # ViGEm axis range is -32768..32767
RECENTER_S = 0.05          # return stick to neutral after 50 ms of silence
STATS_EVERY_S = 5.0


class DS4Listener(threading.Thread):
    """UDP -> virtual DS4 right-stick bridge. start() / stop()."""

    def __init__(self, host: str = "127.0.0.1", port: int = 12345,
                 stick_scale: float = 1.0, log=print):
        super().__init__(daemon=True)
        self.host, self.port = host, port
        self.stick_scale = stick_scale
        self._log = log
        self._stop_event = threading.Event()
        self._sock: socket.socket | None = None
        self._pad = None
        self._driver_ok = False
        self._last_packet = 0.0
        self._centered = True
        self.packets = 0

    # ------------------------------------------------------------------
    @staticmethod
    def _vigem_dll_dir():
        """Best-effort locate of the folder holding ViGEmClient.dll so it can be
        added to the DLL search path, wherever this was unzipped/installed. Only
        ADDS a path; never gates the vgamepad import. Returns the dir or None."""
        import os
        arch = "x64" if sys.maxsize > 2 ** 32 else "x86"
        rel = os.path.join("vgamepad", "win", "vigem", "client", arch)
        candidates = []
        if getattr(sys, "frozen", False) or "__compiled__" in globals():
            candidates.append(os.path.join(os.path.dirname(sys.executable), rel))
        try:
            candidates.append(
                os.path.join(os.path.dirname(os.path.abspath(__file__)), rel))
        except NameError:
            pass
        try:
            import importlib.util
            spec = importlib.util.find_spec("vgamepad")
            if spec and spec.submodule_search_locations:
                candidates.append(os.path.join(
                    spec.submodule_search_locations[0],
                    "win", "vigem", "client", arch))
        except Exception:
            pass
        for d in candidates:
            if os.path.isfile(os.path.join(d, "ViGEmClient.dll")):
                return d
        return None

    def _init_pad(self):
        import os
        dll_dir = self._vigem_dll_dir()
        if dll_dir:
            try:
                os.add_dll_directory(dll_dir)
            except (OSError, AttributeError):
                pass
        try:
            import vgamepad as vg
            cls = getattr(vg, "VDS4Gamepad", None) or getattr(vg, "VDS4Controller")
            if cls is None:
                raise RuntimeError("no DS4 class in vgamepad")
            self._pad = cls()
            self._pad.reset()
            self._pad.update()
            self._driver_ok = True
            self._log("[DS4] virtual DualShock 4 ready (ViGEm)")
        except Exception as e:
            self._pad = None
            self._driver_ok = False
            self._log(f"[DS4] vgamepad failed: {e}")
            if dll_dir is None:
                self._log("[DS4] ViGEmClient.dll not found — reinstall vgamepad "
                          "or re-extract the folder")
            else:
                self._log("[DS4] install the free ViGEmBus driver (Nefarius) "
                          "— packets received but no stick moves")

    def _apply(self, x: float, y: float):
        if self._pad is None:
            return
        fx = max(-1.0, min(1.0, x * self.stick_scale))
        fy = max(-1.0, min(1.0, y * self.stick_scale))
        try:
            # Float API maps -1..1 to the DS4 stick's 0..255 range (128 = centre).
            # The raw right_joystick() with a ±32767 value set centre to 0, which
            # a DS4 reads as "stick full up" — hence the aim drifting straight up.
            self._pad.right_joystick_float(x_value_float=fx, y_value_float=fy)
            self._pad.update()
            self._centered = (fx == 0.0 and fy == 0.0)
        except Exception:
            pass

    # ------------------------------------------------------------------
    def run(self):
        self._init_pad()
        self._apply(0.0, 0.0)            # force the right stick to centre on start
        try:
            self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self._sock.bind((self.host, self.port))
            self._sock.settimeout(0.05)
        except OSError as e:
            self._log(f"[DS4] bind failed on {self.host}:{self.port} — {e}")
            return

        self._log(f"[DS4] listening on {self.host}:{self.port}")
        stats_ts = time.time()
        stats_count = 0

        while not self._stop_event.is_set():
            data = None
            try:
                data, _ = self._sock.recvfrom(64)
            except socket.timeout:
                pass
            except OSError:
                break

            if data:
                try:
                    parts = data.decode("ascii", "ignore").strip().split(",")
                    x, y = float(parts[0]), float(parts[1])
                except (ValueError, IndexError):
                    x = y = 0.0
                self._last_packet = time.time()
                self.packets += 1
                stats_count += 1
                self._apply(x, y)

            # dead-man's switch: silence -> stick back to neutral
            if (not self._centered
                    and time.time() - self._last_packet > RECENTER_S):
                self._apply(0.0, 0.0)

            if time.time() - stats_ts >= STATS_EVERY_S:
                rate = stats_count / (time.time() - stats_ts)
                self._log(f"[DS4] receiving {rate:.0f} packets/s"
                          + ("" if self._driver_ok else " (no driver)"))
                stats_ts = time.time()
                stats_count = 0

        self._apply(0.0, 0.0)
        self._log("[DS4] listener stopped")

    def stop(self):
        self._stop_event.set()
        try:
            if self._sock is not None:
                self._sock.close()
        except Exception:
            pass


def main():
    import argparse
    p = argparse.ArgumentParser(description="clarity UDP -> DS4 listener")
    p.add_argument("--host", default="0.0.0.0",
                   help="bind address (0.0.0.0 = all interfaces, for 2-PC)")
    p.add_argument("--port", type=int, default=12345)
    args = p.parse_args()

    listener = DS4Listener(host=args.host, port=args.port)
    listener.start()
    print("listening — Ctrl+C to quit")
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        listener.stop()
        listener.join(timeout=1.0)


if __name__ == "__main__":
    main()
