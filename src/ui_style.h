// Colori, misure e piccoli aiuti di disegno condivisi da schermata principale e menu.
#pragma once

#include <M5Unified.h>

namespace UiStyle {

constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

// colori RGB565
constexpr uint16_t C_BG      = lgfx::color565(10, 12, 18);
constexpr uint16_t C_HEADER  = lgfx::color565(24, 28, 40);
constexpr uint16_t C_PANEL   = lgfx::color565(26, 30, 42);
constexpr uint16_t C_GRID    = lgfx::color565(55, 62, 80);
constexpr uint16_t C_RING    = lgfx::color565(110, 120, 145);
constexpr uint16_t C_TEXT    = lgfx::color565(235, 238, 245);
constexpr uint16_t C_DIM     = lgfx::color565(130, 138, 158);
constexpr uint16_t C_BAR_BG  = lgfx::color565(48, 54, 70);
constexpr uint16_t C_OK      = lgfx::color565(40, 190, 90);
constexpr uint16_t C_ERR     = lgfx::color565(220, 50, 50);
constexpr uint16_t C_WARN    = lgfx::color565(240, 180, 30);
constexpr uint16_t C_BTN     = lgfx::color565(48, 56, 76);
constexpr uint16_t C_BTN_ON  = lgfx::color565(235, 238, 245);
constexpr uint16_t C_STOP    = lgfx::color565(190, 40, 40);
constexpr uint16_t C_RESUME  = lgfx::color565(30, 150, 70);
constexpr uint16_t C_ERRBOX  = lgfx::color565(70, 20, 24);
constexpr uint16_t C_ACCENT  = lgfx::color565(40, 120, 220);

struct Button {
    int x, y, w, h;
};

inline bool inRect(int px, int py, const Button& b) {
    return px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h;
}

// Tasto arrotondato con testo centrato; se il testo non entra usa un font piu' piccolo.
inline void drawButton(LovyanGFX& c, const Button& b, const char* label, uint16_t bg, uint16_t fg) {
    c.fillRoundRect(b.x, b.y, b.w, b.h, 7, bg);
    c.setFont(&fonts::FreeSansBold9pt7b);
    if (c.textWidth(label) > b.w - 6) c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(fg);
    c.drawString(label, b.x + b.w / 2, b.y + b.h / 2 + 1);
}

}  // namespace UiStyle
