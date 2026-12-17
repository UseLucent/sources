"""Probe: does revisiting the Settings page rebuild Configs into it?

Finding under test (main_newgui.py:2153-2163 `_on_nav`):

    if idx == 5 and page._built:            # "Configs: refresh listing on revisit"
        self._build_configs(page, rebuild=True)
    ...
    if idx == 4 and hasattr(self, "_model_row"):
        self._model_row.rescan()

NAV_ITEMS index 3 = Misc, 4 = Configs, 5 = Settings. Both guards look shifted by +1
(as if 1-based), which would mean:
  - Settings (idx 5) gets wiped and replaced by config cards on the second visit
  - Configs (idx 4) never rebuilds its listing, and Misc (idx 3) never rescans models

Run:  py -3.10 tools/probe_nav_revisit.py   (from the clarity c++ repo, oracle must be at ../clarity v3)
"""
import os
import sys
from pathlib import Path

ORACLE_SRC = Path(__file__).resolve().parent.parent / "oracle" / "source"
if not ORACLE_SRC.is_dir():
    ORACLE_SRC = Path(r"C:\Users\lnnr\Documents\clarity v3\source")

os.environ["QT_QPA_PLATFORM"] = "offscreen"
sys.path.insert(0, str(ORACLE_SRC))
os.chdir(ORACLE_SRC)

from PySide6.QtWidgets import QApplication, QLabel  # noqa: E402

import main_newgui as g  # noqa: E402

app = QApplication([])
app.setFont(__import__("PySide6.QtGui", fromlist=["QFont"]).QFont(g.load_fonts()))
win = g.ClientWindow()

SETTINGS, CONFIGS, MISC = 5, 4, 3


def labels(idx):
    """Labels that would actually be seen: isHidden() is the widget's own flag, so a
    label inside a hidden card still reports False - isVisibleTo() accounts for ancestors."""
    for _ in range(5):
        app.processEvents()
    page = win._pages[idx]
    return [w.text()[:34] for w in page._body.findChildren(QLabel)
            if w.isVisibleTo(page._body)]


print("--- misc/configs/settings after first visit each ---")
for idx in (MISC, CONFIGS, SETTINGS):
    win._on_nav(idx)
print(f"settings labels: {labels(SETTINGS)}")
print(f"configs  labels: {labels(CONFIGS)}")

print("\n--- revisit settings (idx 5) ---")
win._on_nav(0)
win._on_nav(SETTINGS)
after = labels(SETTINGS)
print(f"settings labels: {after}")

print("\n--- revisit configs (idx 4) ---")
win._flash = None
win._on_nav(0)
win._on_nav(CONFIGS)
print(f"configs  labels: {labels(CONFIGS)}")

verdict_settings = any("Load, update" in t or "How it works" in t for t in after)
print("\nVERDICT: revisiting Settings replaces its content with Configs ->", verdict_settings)

# the Log widget lived on the settings page it just got cleared away: does _on_log still work?
try:
    win._on_log("[probe] after revisit")
    print("_on_log after revisit                             -> ok")
except Exception as e:
    print(f"_on_log after revisit                             -> RAISES {type(e).__name__}: {e}")

# and the guard meant for Misc (idx 3) fires on Configs (idx 4) instead
print("model row rescan fires on idx 4 (Configs)          ->",
      hasattr(win, "_model_row"))
