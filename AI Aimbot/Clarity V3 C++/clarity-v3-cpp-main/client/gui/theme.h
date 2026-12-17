#pragma once
// Design tokens, lifted from the oracle's constants (main_newgui.py:480-497) and PROMPT.md's
// token table. One place so the widgets and the stylesheet cannot drift.

#include <QColor>
#include <QString>

namespace clarity::gui::theme {

inline constexpr int kPanelWidth = 748;
inline constexpr int kPanelHeight = 588;
inline constexpr int kMargin = 40;          // shadow room around the panel
inline constexpr int kSidebarWidth = 168;
inline constexpr int kTopBarHeight = 44;
inline constexpr int kFadeHeight = 56;
inline constexpr int kRadius = 14;
inline constexpr int kCardRadius = 11;
inline constexpr int kNavRadius = 19;
inline constexpr int kNavHeight = 38;
inline constexpr int kCardHeight = 66;
inline constexpr int kToggleWidth = 40;
inline constexpr int kToggleHeight = 22;
inline constexpr int kToggleKnob = 16;

inline QColor windowBg() { return QColor(14, 14, 16, 242); }
inline QColor windowBorder() { return QColor(255, 255, 255, 14); }
inline QColor card() { return QColor(0x1B, 0x1B, 0x1E); }
inline QColor cardHover() { return QColor(0x1F, 0x1F, 0x24); }
inline QColor accent() { return QColor(0xF3, 0x52, 0x6C); }
inline QColor accentHover() { return QColor(0xFF, 0x64, 0x80); }
inline QColor onAccent() { return QColor(0x1A, 0x10, 0x13); }
inline QColor text() { return QColor(0xEC, 0xEC, 0xEF); }
inline QColor textMuted() { return QColor(0x78, 0x78, 0x80); }
inline QColor iconIdle() { return QColor(0x8A, 0x8A, 0x92); }
inline QColor iconHover() { return QColor(0xC9, 0xC9, 0xCF); }
inline QColor gearIdle() { return QColor(0x6E, 0x6E, 0x76); }
inline QColor gearHover() { return QColor(0xBC, 0xBC, 0xC4); }
inline QColor brand() { return QColor(0x6E, 0x6E, 0x75); }
inline QColor trackOff() { return QColor(0x26, 0x26, 0x2C); }
inline QColor knobOff() { return QColor(0x4C, 0x4C, 0x56); }
inline QColor knobOn() { return QColor(0x0F, 0x0F, 0x12); }
inline QColor divider() { return QColor(255, 255, 255, 13); }
inline QColor hoverOverlay() { return QColor(255, 255, 255, 11); }

// Poppins with the oracle's fallback chain
QString fontFamily();

// inline SVG for a nav icon, with "{c}" ready for the state colour
QString iconName(int index);

// filled cog used by module-card settings buttons
QString gearIcon();

}  // namespace clarity::gui::theme
