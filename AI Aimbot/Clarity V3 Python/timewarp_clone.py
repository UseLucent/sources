#!/usr/bin/env python3
"""
timewarp_clone.py
-----------------
Pixel-faithful PySide6 recreation of the "timewarp" dark / pink client GUI.

Run:        python timewarp_clone.py
Preview:    python timewarp_clone.py --screenshot preview.png
No blur:    python timewarp_clone.py --no-blur
Esc closes the window.
"""
from __future__ import annotations

import ctypes
import os
import sys
from pathlib import Path

from PySide6.QtCore import (QEasingCurve, QPropertyAnimation, QPoint, QPointF,
                            QRectF, QSize, Qt, Property)
from PySide6.QtGui import (QColor, QFont, QFontDatabase, QIcon,
                           QLinearGradient, QPainter, QPixmap, QRadialGradient)
from PySide6.QtSvg import QSvgRenderer
from PySide6.QtWidgets import (QAbstractButton, QApplication, QButtonGroup,
                               QFrame, QGraphicsDropShadowEffect, QHBoxLayout,
                               QLabel, QPushButton, QScrollArea, QSizePolicy,
                               QVBoxLayout, QWidget)

# --------------------------------------------------------------------------
# Design tokens
# --------------------------------------------------------------------------
WINDOW_BG_RGBA = "rgba(14, 14, 16, 242)"
BG_COLOR       = QColor(14, 14, 16, 242)      # used by the scroll fades
CARD           = "#1B1B1E"
CARD_HOVER     = "#1F1F24"
ACCENT         = "#F3526C"
ACCENT_HOVER   = "#FF6480"
ON_ACCENT      = "#1A1013"                     # dark text on the pink pill
TEXT           = "#ECECEF"
TEXT_MUTED     = "#787880"
ICON_IDLE      = "#8A8A92"
ICON_HOVER     = "#C9C9CF"
GEAR_IDLE      = "#6E6E76"
GEAR_HOVER     = "#BCBCC4"
TRACK_OFF      = "#26262C"
KNOB_OFF       = "#4C4C56"
KNOB_ON        = "#0F0F12"
DIVIDER        = "rgba(255,255,255,0.05)"

SIDEBAR_W    = 168
NAV_H        = 38
NAV_RADIUS   = 19
CARD_RADIUS  = 11
TOPBAR_H     = 44
FADE_H       = 56
PANEL_W      = 748
PANEL_H      = 588
MARGIN       = 40                               # transparent ring for the shadow

MODULES = [
    ("Aim Assist",  "Aims at players for you",        False),
    ("Auto Clicker", "Clicks while holding LMB",      True),
    ("Auto Block",  "Blocks after hitting a player",  False),
    ("Back Track",  "Hit players at their past position", False),
    ("Jump Reset",  "Jumps on hit to reduce knockback", False),
    ("Reach",       "Increases attack range",         False),
    ("Velocity",    "Reduces knockback taken",        False),
]

NAV_ITEMS = [
    ("Combat",   "target"),
    ("Player",   "player"),
    ("Move",     "move"),
    ("Visuals",  "eye"),
    ("Misc",     "code"),
    ("Friends",  "friends"),
    ("Configs",  "folder"),
    ("Settings", "sliders"),
]

# --------------------------------------------------------------------------
# Inline stroke icons (24x24, "{c}" is replaced by the current color)
# --------------------------------------------------------------------------
def _svg(body: str) -> str:
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" '
            'fill="none" stroke="{c}" stroke-width="1.8" '
            'stroke-linecap="round" stroke-linejoin="round">' + body + "</svg>")


def _fsvg(body: str) -> str:
    """Fill-based icon (used for the cog)."""
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" '
            'fill="{c}" stroke="none">' + body + "</svg>")


ICONS = {
    "target": _svg('<circle cx="12" cy="12" r="7.4"/>'
                   '<circle cx="12" cy="12" r="3.4"/>'
                   '<circle cx="12" cy="12" r="0.9" fill="{c}" stroke="none"/>'),
    "player": _svg('<circle cx="12" cy="7.6" r="3.1"/>'
                   '<path d="M5.6 19.4c0-3.5 2.9-5.9 6.4-5.9s6.4 2.4 6.4 5.9"/>'),
    "move":   _svg('<circle cx="13.5" cy="4.8" r="2.1"/>'
                   '<path d="M13 9.3 9.8 12.3"/>'
                   '<path d="M13 9.3 15.2 13.2 12.2 16.8 13.2 20.8"/>'
                   '<path d="M15.2 13.2 18.4 16.2 16.9 19.8"/>'
                   '<path d="M13 9.3 16.2 11.1 18.8 9.8"/>'),
    "eye":    _svg('<path d="M2.8 12C6 7.2 9 5.4 12 5.4s6 1.8 9.2 6.6'
                   'C18 16.8 15 18.6 12 18.6S6 16.8 2.8 12Z"/>'
                   '<circle cx="12" cy="12" r="2.7"/>'),
    "code":   _svg('<path d="M8.4 7.2 4 12l4.4 4.8"/>'
                   '<path d="M15.6 7.2 20 12l-4.4 4.8"/>'),
    "friends": _svg('<circle cx="9.6" cy="7.6" r="3"/>'
                    '<path d="M3.8 19.2c0-3.3 2.6-5.6 5.8-5.6 2.1 0 3.8 1 4.8 2.6"/>'
                    '<path d="M17.8 15.2v5"/>'
                    '<path d="M15.3 17.7h5"/>'),
    "folder": _svg('<path d="M3.6 7.2c0-1 .8-1.8 1.8-1.8h3.9l2.1 2.6h7.2'
                   'c1 0 1.8.8 1.8 1.8v7.4c0 1-.8 1.8-1.8 1.8H5.4'
                   'c-1 0-1.8-.8-1.8-1.8Z"/>'),
    "sliders": _svg('<path d="M4 7.4h16"/><path d="M4 12h16"/><path d="M4 16.6h16"/>'
                    '<circle cx="9.2" cy="7.4" r="2" fill="{c}" stroke="none"/>'
                    '<circle cx="14.8" cy="12" r="2" fill="{c}" stroke="none"/>'
                    '<circle cx="7.6" cy="16.6" r="2" fill="{c}" stroke="none"/>'),
    "gear": _fsvg('<path d="M19.14 12.94c.04-.3.06-.61.06-.94 0-.32-.02-.64-.07-.94'
                  'l2.03-1.58c.18-.14.23-.41.12-.61l-1.92-3.32c-.12-.22-.37-.29-.61-.22'
                  'l-2.39.96c-.5-.38-1.03-.7-1.62-.94L14.4 2.81c-.04-.24-.24-.41-.5-.41'
                  'h-3.84c-.24 0-.43.17-.47.41l-.36 2.54c-.59.24-1.13.57-1.62.94l-2.39-.96'
                  'c-.22-.08-.47 0-.61.22L2.7 8.87c-.12.22-.07.47.12.61l2.03 1.58'
                  'c-.05.3-.09.63-.09.94s.02.64.07.94l-2.03 1.58c-.18.14-.23.41-.12.61'
                  'l1.92 3.32c.12.22.39.29.61.22l2.39-.96c.5.38 1.03.7 1.62.94l.36 2.54'
                  'c.05.24.24.41.47.41h3.84c.24 0 .44-.17.47-.41l.36-2.54'
                  'c.59-.24 1.13-.56 1.62-.94l2.39.96c.22.08.47 0 .61-.22l1.92-3.32'
                  'c.12-.22.07-.47-.12-.61l-2.01-1.58zM12 15.6c-1.98 0-3.6-1.62-3.6-3.6'
                  's1.62-3.6 3.6-3.6 3.6 1.62 3.6 3.6-1.62 3.6-3.6 3.6z"/>'),
}


def svg_pixmap(body: str, color: str, size: int, dpr: float = 2.0) -> QPixmap:
    """Render an inline SVG to a crisp pixmap tinted with `color`."""
    renderer = QSvgRenderer(body.replace("{c}", color).encode("utf-8"))
    pm = QPixmap(int(size * dpr), int(size * dpr))
    pm.setDevicePixelRatio(dpr)
    pm.fill(Qt.GlobalColor.transparent)
    p = QPainter(pm)
    renderer.render(p, QRectF(0, 0, size, size))
    p.end()
    return pm


def mix(a: QColor, b: QColor, t: float) -> QColor:
    return QColor(int(a.red() + (b.red() - a.red()) * t),
                  int(a.green() + (b.green() - a.green()) * t),
                  int(a.blue() + (b.blue() - a.blue()) * t))


# --------------------------------------------------------------------------
# Style sheet
# --------------------------------------------------------------------------
QSS = f"""
#panel {{
    background: {WINDOW_BG_RGBA};
    border: 1px solid rgba(255,255,255,0.055);
    border-radius: 14px;
}}
#sidebar, #topbar, #body {{ background: transparent; }}
#divider {{ background: {DIVIDER}; }}
#brand {{ color: #6E6E75; font-size: 11.5px; font-weight: 600; background: transparent; }}
QScrollArea {{ background: transparent; border: none; }}
QScrollArea > QWidget > QWidget {{ background: transparent; }}
#card {{ background: {CARD}; border-radius: {CARD_RADIUS}px; }}
#card:hover {{ background: {CARD_HOVER}; }}
#gear {{ background: transparent; border: none; border-radius: 8px; }}
#gear:hover {{ background: rgba(255,255,255,0.05); }}
"""

# --------------------------------------------------------------------------
# Widgets
# --------------------------------------------------------------------------
class Toggle(QAbstractButton):
    """Animated iOS-style toggle: dark track when off, pink when on."""

    def __init__(self, checked: bool = False, parent: QWidget | None = None):
        super().__init__(parent)
        self.setCheckable(True)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.setFixedSize(40, 22)
        self._offset = 1.0 if checked else 0.0
        self._anim = QPropertyAnimation(self, b"offset", self)
        self._anim.setDuration(180)
        self._anim.setEasingCurve(QEasingCurve.Type.OutCubic)
        self.setChecked(checked)
        self.toggled.connect(self._run)

    def _run(self, on: bool):
        self._anim.stop()
        self._anim.setStartValue(self._offset)
        self._anim.setEndValue(1.0 if on else 0.0)
        self._anim.start()

    def _get(self) -> float:
        return self._offset

    def _set(self, v: float):
        self._offset = v
        self.update()

    offset = Property(float, _get, _set)

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        w, h = self.width(), self.height()
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(mix(QColor(TRACK_OFF), QColor(ACCENT), self._offset))
        p.drawRoundedRect(QRectF(0, 0, w, h), h / 2, h / 2)
        d = h - 6
        x = 3 + self._offset * (w - 6 - d)
        p.setBrush(mix(QColor(KNOB_OFF), QColor(KNOB_ON), self._offset))
        p.drawEllipse(QRectF(x, 3, d, d))
        p.end()


class NavItem(QAbstractButton):
    """Sidebar entry: icon + label inside a pill that turns pink when active."""

    def __init__(self, label: str, icon_body: str, parent: QWidget | None = None):
        super().__init__(parent)
        self.setObjectName("nav")
        self.setCheckable(True)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.setFixedHeight(NAV_H)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self._icon_body = icon_body
        lay = QHBoxLayout(self)
        lay.setContentsMargins(16, 0, 10, 0)
        lay.setSpacing(11)
        self._icon = QLabel()
        self._icon.setFixedSize(19, 19)
        self._icon.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self._text = QLabel(label)
        self._text.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        lay.addWidget(self._icon)
        lay.addWidget(self._text)
        lay.addStretch(1)
        self._hover = False
        self._refresh()

    def enterEvent(self, e):
        self._hover = True
        self._refresh()
        super().enterEvent(e)

    def leaveEvent(self, e):
        self._hover = False
        self._refresh()
        super().leaveEvent(e)

    def setChecked(self, v: bool):
        super().setChecked(v)
        self._refresh()

    def _refresh(self):
        fg = ON_ACCENT if self.isChecked() else (ICON_HOVER if self._hover else ICON_IDLE)
        self._icon.setPixmap(svg_pixmap(self._icon_body, fg, 19))
        self._text.setStyleSheet(
            f"color:{fg}; font-size:13.5px; font-weight:600; background:transparent;")

    def paintEvent(self, _):  # paint the pill background ourselves
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setPen(Qt.PenStyle.NoPen)
        if self.isChecked():
            p.setBrush(QColor(ACCENT_HOVER if self._hover else ACCENT))
            p.drawRoundedRect(QRectF(self.rect()), NAV_RADIUS, NAV_RADIUS)
        elif self._hover:
            p.setBrush(QColor(255, 255, 255, 12))
            p.drawRoundedRect(QRectF(self.rect()), NAV_RADIUS, NAV_RADIUS)
        p.end()


class IconButton(QPushButton):
    """Flat square button whose icon changes tint on hover (the gear)."""

    def __init__(self, body: str, idle: str, hover: str,
                 icon_size: int = 16, box: int = 30, parent: QWidget | None = None):
        super().__init__(parent)
        self.setObjectName("gear")
        self._body, self._idle, self._hover_c, self._s = body, idle, hover, icon_size
        self.setFixedSize(box, box)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self._apply(idle)

    def _apply(self, color: str):
        self.setIcon(QIcon(svg_pixmap(self._body, color, self._s)))
        self.setIconSize(QSize(self._s, self._s))

    def enterEvent(self, e):
        self._apply(self._hover_c)
        super().enterEvent(e)

    def leaveEvent(self, e):
        self._apply(self._idle)
        super().leaveEvent(e)


class ModuleCard(QFrame):
    """One row in the module list: title + description, gear icon, toggle."""

    def __init__(self, name: str, desc: str, enabled: bool = False,
                 parent: QWidget | None = None):
        super().__init__(parent)
        self.setObjectName("card")
        lay = QHBoxLayout(self)
        lay.setContentsMargins(18, 12, 16, 12)
        lay.setSpacing(12)

        col = QVBoxLayout()
        col.setContentsMargins(0, 0, 0, 0)
        col.setSpacing(3)
        self._title = QLabel(name)
        self._desc = QLabel(desc)
        self._desc.setStyleSheet(
            f"color:{TEXT_MUTED}; font-size:11.5px; background:transparent;")
        col.addWidget(self._title)
        col.addWidget(self._desc)
        lay.addLayout(col)
        lay.addStretch(1)

        self._gear = IconButton(ICONS["gear"], GEAR_IDLE, GEAR_HOVER)
        self._toggle = Toggle(enabled)
        self._toggle.toggled.connect(self._on_toggled)
        lay.addWidget(self._gear)
        lay.addWidget(self._toggle)
        self._on_toggled(enabled)

    def _on_toggled(self, on: bool):
        color = ACCENT if on else TEXT
        self._title.setStyleSheet(
            f"color:{color}; font-size:14px; font-weight:600; background:transparent;")


class Fade(QWidget):
    """Gradient overlay that melts the scroll list into the window edge."""

    def __init__(self, color: QColor, bottom: bool = True, parent: QWidget | None = None):
        super().__init__(parent)
        self._c, self._bottom = color, bottom
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)

    def paintEvent(self, _):
        g = QLinearGradient(0, 0, 0, self.height())
        clear = QColor(self._c.red(), self._c.green(), self._c.blue(), 0)
        if self._bottom:
            g.setColorAt(0.0, clear)
            g.setColorAt(1.0, self._c)
        else:
            g.setColorAt(0.0, self._c)
            g.setColorAt(1.0, clear)
        p = QPainter(self)
        p.fillRect(self.rect(), g)
        p.end()


class TopBar(QWidget):
    """Drag strip with the small 'timewarp' wordmark on the right."""

    def __init__(self, parent: QWidget | None = None):
        super().__init__(parent)
        self.setObjectName("topbar")
        self.setFixedHeight(TOPBAR_H)
        lay = QHBoxLayout(self)
        lay.setContentsMargins(0, 0, 20, 0)
        lay.addStretch(1)
        brand = QLabel("timewarp")
        brand.setObjectName("brand")
        lay.addWidget(brand)
        self._drag: QPoint | None = None

    def mousePressEvent(self, e):
        if e.button() == Qt.MouseButton.LeftButton:
            self._drag = e.globalPosition().toPoint() - self.window().frameGeometry().topLeft()

    def mouseMoveEvent(self, e):
        if self._drag is not None and e.buttons() & Qt.MouseButton.LeftButton:
            self.window().move(e.globalPosition().toPoint() - self._drag)

    def mouseReleaseEvent(self, _):
        self._drag = None


class RightPane(QWidget):
    """Top bar + scrollable module list with top/bottom fade overlays."""

    def __init__(self, parent: QWidget | None = None):
        super().__init__(parent)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(0)
        lay.addWidget(TopBar())

        self._scroll = QScrollArea()
        self._scroll.setWidgetResizable(True)
        self._scroll.setFrameShape(QFrame.Shape.NoFrame)
        self._scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        self._scroll.setVerticalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        body = QWidget()
        body.setObjectName("body")
        col = QVBoxLayout(body)
        col.setContentsMargins(16, 4, 16, 28)
        col.setSpacing(11)
        for name, desc, on in MODULES:
            col.addWidget(ModuleCard(name, desc, on))
        col.addStretch(1)
        self._scroll.setWidget(body)
        lay.addWidget(self._scroll, 1)

        self._fade_top = Fade(BG_COLOR, bottom=False, parent=self)
        self._fade_bot = Fade(BG_COLOR, bottom=True, parent=self)
        self._fade_top.raise_()
        self._fade_bot.raise_()

    def resizeEvent(self, e):
        w, h = self.width(), self.height()
        self._fade_top.setGeometry(0, TOPBAR_H, w, 18)
        self._fade_bot.setGeometry(0, h - FADE_H, w, FADE_H)
        super().resizeEvent(e)


class ClientWindow(QWidget):
    """Frameless, translucent window hosting the whole panel."""

    def __init__(self):
        super().__init__()
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Window)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.resize(PANEL_W + 2 * MARGIN, PANEL_H + 2 * MARGIN)
        self.setWindowTitle("timewarp clone")

        outer = QVBoxLayout(self)
        outer.setContentsMargins(MARGIN, MARGIN, MARGIN, MARGIN)
        panel = QFrame()
        panel.setObjectName("panel")
        outer.addWidget(panel)

        shadow = QGraphicsDropShadowEffect(panel)
        shadow.setBlurRadius(48)
        shadow.setOffset(0, 16)
        shadow.setColor(QColor(0, 0, 0, 150))
        panel.setGraphicsEffect(shadow)

        row = QHBoxLayout(panel)
        row.setContentsMargins(0, 0, 0, 0)
        row.setSpacing(0)

        # --- sidebar -----------------------------------------------------
        sidebar = QFrame()
        sidebar.setObjectName("sidebar")
        sidebar.setFixedWidth(SIDEBAR_W)
        side = QVBoxLayout(sidebar)
        side.setContentsMargins(12, 16, 12, 12)
        side.setSpacing(6)
        group = QButtonGroup(self)
        group.setExclusive(True)
        for i, (label, key) in enumerate(NAV_ITEMS):
            item = NavItem(label, ICONS[key])
            group.addButton(item)
            side.addWidget(item)
            if i == 0:
                item.setChecked(True)
        side.addStretch(1)
        row.addWidget(sidebar)

        divider = QFrame()
        divider.setObjectName("divider")
        divider.setFixedWidth(1)
        row.addWidget(divider)

        row.addWidget(RightPane(), 1)

    def keyPressEvent(self, e):
        if e.key() == Qt.Key.Key_Escape:
            self.close()


# --------------------------------------------------------------------------
# Windows acrylic blur (optional, silently skipped on failure)
# --------------------------------------------------------------------------
def enable_blur(hwnd: int):
    try:
        class ACCENTPOLICY(ctypes.Structure):
            _fields_ = [("AccentState", ctypes.c_int),
                        ("AccentFlags", ctypes.c_int),
                        ("GradientColor", ctypes.c_uint32),
                        ("AnimationId", ctypes.c_int)]

        class WINCOMPATTRDATA(ctypes.Structure):
            _fields_ = [("Attribute", ctypes.c_int),
                        ("Data", ctypes.c_void_p),
                        ("SizeOfData", ctypes.c_size_t)]

        accent = ACCENTPOLICY(4, 0, 0x20101012, 0)   # ACCENT_ENABLE_ACRYLICBLURBEHIND
        data = WINCOMPATTRDATA(19, ctypes.cast(ctypes.pointer(accent), ctypes.c_void_p),
                               ctypes.sizeof(accent))  # WCA_ACCENT_POLICY
        ctypes.windll.user32.SetWindowCompositionAttribute(hwnd, ctypes.byref(data))
    except Exception:
        pass


# --------------------------------------------------------------------------
# Helpers
# --------------------------------------------------------------------------
def load_fonts() -> str:
    fonts = Path(__file__).resolve().parent / "assets" / "fonts"
    if fonts.is_dir():
        for f in sorted(fonts.glob("*.ttf")):
            QFontDatabase.addApplicationFont(str(f))
    for family in ("Poppins", "Inter", "Segoe UI"):
        if family in QFontDatabase.families():
            return family
    return "sans-serif"


def screenshot(win: QWidget, path: str):
    """Render the window over a fake pink wallpaper and save a PNG."""
    wall = QPixmap(win.size())
    p = QPainter(wall)
    p.fillRect(wall.rect(), QColor("#14060C"))
    g = QRadialGradient(QPointF(win.width() * 0.32, win.height() * 0.02),
                        win.width() * 0.8)
    g.setColorAt(0.0, QColor("#F06284"))
    g.setColorAt(0.55, QColor("#7E2440"))
    g.setColorAt(1.0, QColor("#14060C"))
    p.fillRect(wall.rect(), g)
    win.render(p, QPoint(0, 0))
    p.end()
    wall.save(path)


def main() -> int:
    shot = None
    if "--screenshot" in sys.argv:
        shot = sys.argv[sys.argv.index("--screenshot") + 1]
        os.environ["QT_QPA_PLATFORM"] = "offscreen"

    app = QApplication(sys.argv)
    app.setFont(QFont(load_fonts()))
    app.setStyleSheet(QSS)

    win = ClientWindow()
    win.show()

    if shot:
        app.processEvents()
        screenshot(win, shot)
        return 0

    if sys.platform == "win32" and "--no-blur" not in sys.argv:
        enable_blur(int(win.winId()))
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
