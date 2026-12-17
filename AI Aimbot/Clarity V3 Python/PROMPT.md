# "timewarp" GUI — Clone Specification & Prompt

Everything needed to recreate the reference GUI (dark glassy client menu with a pink
accent, sidebar navigation, and a scrollable module list) in **Python + PySide6**.

A working implementation lives in `timewarp_clone.py` — run it with:

```
python timewarp_clone.py                  # interactive window (Esc to close)
python timewarp_clone.py --screenshot x.png   # render a preview PNG
python timewarp_clone.py --no-blur        # disable Windows acrylic blur
```

---

## 1. Paste-ready prompt

> Build a desktop GUI in Python with PySide6 that clones this design: a frameless,
> translucent, rounded (14 px radius) dark window, ~748×588 px, floating with a soft
> drop shadow (blur 48, y-offset 16, black 60%) and optional Windows acrylic blur
> behind it. Left sidebar 168 px wide containing 8 vertical nav items (Combat, Player,
> Move, Visuals, Misc, Friends, Configs, Settings). Each nav item is a 38 px-tall
> fully-rounded pill with a 19 px stroke icon and a 13.5 px semi-bold label; idle
> state is gray (#8A8A92), hover is a 4–5 % white overlay, and the active item has a
> solid pink (#F3526C) pill with dark (#1A1013) icon + text. A 1 px divider
> (rgba(255,255,255,0.05)) separates the sidebar from the content. The content area
> has a 44 px top drag bar with the lowercase wordmark "timewarp" right-aligned in
> 11.5 px muted gray (#6E6E75), then a vertical scroll list of module cards with
> hidden scrollbars. Each card (~66 px tall, 11 px corner radius, background #1B1B1E,
> hover #1F1F24, 11 px gaps, 16 px side margins) contains: a bold 14 px title with an
> 11.5 px muted-gray (#787880) description under it, a 30×30 gear icon button
> (#6E6E76, hover #BCBCC4 on a 5 % white rounded square), and a 40×22 animated
> toggle switch. Toggle off: track #26262C, knob #4C4C56 on the left. Toggle on:
> track #F3526C, knob #0F0F12 on the right; animate knob position and colors over
> ~180 ms ease-out-cubic. When a module is enabled, its title text turns pink
> (#F3526C). Font: Poppins (fallback Inter, then Segoe UI). Bottom of the scroll list
> fades out with a 56 px gradient into the window background; the top has a subtle
> 18 px fade. Window background rgba(14,14,16,242) with a 1 px rgba(255,255,255,0.055)
> border. Demo data: Aim Assist / "Aims at players for you" (off), Auto Clicker /
> "Clicks while holding LMB" (on), Auto Block / "Blocks after hitting a player",
> Back Track / "Hit players at their past position", Jump Reset / "Jumps on hit to
> reduce knockback", Reach / "Increases attack range", Velocity / "Reduces knockback
> taken". Esc closes the window; the top bar drags the window.

---

## 2. Design tokens

### Colors

| Token          | Value                 | Used for                                        |
| -------------- | --------------------- | ----------------------------------------------- |
| `window-bg`    | `rgba(14,14,16,242)`  | window panel, scroll-fade gradient end color     |
| `window-border`| `rgba(255,255,255,.055)` | 1 px panel outline                           |
| `card`         | `#1B1B1E`             | module card background                           |
| `card-hover`   | `#1F1F24`             | module card hover                                |
| `accent`       | `#F3526C`             | active nav pill, on-toggle track, enabled title  |
| `accent-hover` | `#FF6480`             | active pill hover                                |
| `on-accent`    | `#1A1013`             | text + icon sitting on the pink pill             |
| `text`         | `#ECECEF`             | module titles (disabled state)                   |
| `text-muted`   | `#787880`             | module descriptions                              |
| `icon-idle`    | `#8A8A92`             | nav icons/labels idle                            |
| `icon-hover`   | `#C9C9CF`             | nav icons/labels hover                           |
| `gear-idle`    | `#6E6E76`             | settings cog                                     |
| `gear-hover`   | `#BCBCC4`             | settings cog hover                               |
| `brand`        | `#6E6E75`             | "timewarp" wordmark                              |
| `track-off`    | `#26262C`             | toggle track, off                                |
| `knob-off`     | `#4C4C56`             | toggle knob, off                                 |
| `knob-on`      | `#0F0F12`             | toggle knob, on                                  |
| `divider`      | `rgba(255,255,255,.05)` | sidebar/content separator                      |
| hover overlay  | `rgba(255,255,255,.045)` | nav hover, gear hover background               |

### Typography

| Element             | Family   | Size   | Weight        | Color                |
| ------------------- | -------- | ------ | ------------- | -------------------- |
| Nav label           | Poppins  | 13.5px | 600 SemiBold  | icon-idle/hover/on-accent |
| Module title        | Poppins  | 14px   | 600 SemiBold  | `#ECECEF` / accent when on |
| Module description  | Poppins  | 11.5px | 400 Regular   | `#787880`            |
| Wordmark            | Poppins  | 11.5px | 600 SemiBold  | `#6E6E75`            |

Fallback stack: `Poppins → Inter → Segoe UI`. TTFs ship in `assets/fonts/` and are
registered through `QFontDatabase.addApplicationFont()`.

### Layout metrics

```
window panel ......... 748 × 588, radius 14, transparent outer margin 40 (for shadow)
sidebar .............. 168 wide, padding 16 top / 12 sides, item gap 6
nav item ............. height 38, pill radius 19, icon 19, icon→text gap 11, left pad 16
divider .............. 1 px, full height
top bar .............. 44 tall, wordmark right margin 20
scroll list .......... side margins 16, top 4, bottom 28, card gap 11
module card .......... ~66 tall, radius 11, padding L18 / R16 / V12, inner gap 12
gear button .......... 30 × 30, radius 8, icon 16
toggle ............... 40 × 22, knob 16 (3 px inset), travel = 40 − 6 − 16 = 18 px
fades ................ bottom 56 px, top 18 px, gradient → window-bg
drop shadow .......... blur 48, offset (0, 16), rgba(0,0,0,150)
```

---

## 3. Component behavior

- **NavItem** — checkable, exclusive `QButtonGroup`. Paints its own pill
  (`QPainter`, antialiased): transparent → 4.5 % white on hover → solid accent when
  checked (`accent-hover` when hovered). Icon is re-tinted per state by re-rendering
  the inline SVG with the state color (QSS can't recolor icons — always re-render).
- **Toggle** — `QAbstractButton`, checkable, 40×22. Single float property
  `offset ∈ [0,1]` animated by `QPropertyAnimation` (180 ms, `OutCubic`); track and
  knob colors are lerped from the same offset in `paintEvent`.
- **ModuleCard** — `QFrame` styled via QSS (`#card`, `#card:hover`). Listens to the
  toggle's `toggled` signal to flip the title between `text` and `accent`.
- **Scroll fades** — transparent-to-window-bg `QLinearGradient` overlays, children of
  the right pane, `WA_TransparentForMouseEvents`, repositioned in `resizeEvent`.
- **Window** — `FramelessWindowHint + WA_TranslucentBackground`; panel `QFrame`
  carries the rounded QSS + `QGraphicsDropShadowEffect`. Dragging is implemented on
  the top bar (`globalPosition − frameGeometry.topLeft`). `Esc` → `close()`.
- **Acrylic blur (Windows)** — `SetWindowCompositionAttribute` via `ctypes`,
  `ACCENT_ENABLE_ACRYLICBLURBEHIND`, tint `0x20101012`. Wrapped in try/except,
  `--no-blur` to disable.

### Icons (24×24 viewBox, 1.8 px stroke, round caps)

target (Combat) · user (Player) · running figure (Move) · eye (Visuals) ·
`</>` (Misc) · user-plus (Friends) · folder (Configs) · three sliders (Settings) ·
cog (per-module settings, filled Material-style path). All inline SVG strings with a
`{c}` placeholder that gets string-replaced with the current state color, rendered by
`QSvgRenderer` into a 2× pixmap for crispness.

---

## 4. PySide6 gotchas worth knowing

1. **SVGs without width/height render tiny** — pass an explicit target rect:
   `renderer.render(painter, QRectF(0, 0, size, size))`.
2. **QSS `:checked` doesn't work on a plain custom widget** via `opt.initFrom(self)`
   (the `State_On` flag is only set by `QAbstractButton::initStyleOption`). Easiest
   fix: paint state-dependent backgrounds manually in `paintEvent`.
3. **Icon colors in QSS are impossible** — re-render pixmaps on state change.
4. **Translucent frameless windows** need `WA_TranslucentBackground` *and* the
   rounded background drawn on a child widget; keep an outer margin for the shadow.
5. **`QScrollArea` transparency** needs both `border: none; background: transparent`
   on the area *and* a transparent viewport (`QScrollArea > QWidget > QWidget`).
