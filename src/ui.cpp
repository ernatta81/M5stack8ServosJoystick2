#include "ui.h"

#include <M5Unified.h>
#include <math.h>

#include "arm.h"
#include "config.h"
#include "serial_log.h"

namespace {

// ----------------------------------------------------------------------------
//  Layout e colori
// ----------------------------------------------------------------------------
constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;

constexpr int HEADER_H = 26;

constexpr int JOY_CX = 82;   // centro del cerchio joystick
constexpr int JOY_CY = 102;
constexpr int JOY_R  = 60;

constexpr int LIST_X   = 166;  // pannello servo
constexpr int LIST_Y   = 30;
constexpr int LIST_W   = 150;
constexpr int ROW_H    = 34;

constexpr int BTN_Y = 206;
constexpr int BTN_H = 30;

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

M5Canvas    g_canvas(&M5.Display);
bool        g_canvasOk = false;
ArmSnapshot g_snap;

uint32_t g_lastFrameMs  = 0;
int      g_flashBtn     = -1;
uint32_t g_flashUntil   = 0;
char     g_toast[48]    = "";
uint32_t g_toastUntil   = 0;

struct Button {
    int x, y, w, h;
};
const Button BUTTONS[3] = {
    {4, BTN_Y, 100, BTN_H},    // MODO
    {110, BTN_Y, 100, BTN_H},  // HOME
    {216, BTN_Y, 100, BTN_H},  // STOP / RIPRENDI
};

// Colore RGB888 della modalita' attiva e sua versione scurita
uint32_t modeColor(uint8_t mode) { return MODES[mode % NUM_MODES].ledColor; }

uint32_t dimColor(uint32_t rgb, float f) {
    const uint32_t r = (uint32_t)(((rgb >> 16) & 0xFF) * f);
    const uint32_t g = (uint32_t)(((rgb >> 8) & 0xFF) * f);
    const uint32_t b = (uint32_t)((rgb & 0xFF) * f);
    return (r << 16) | (g << 8) | b;
}

bool inRect(int px, int py, const Button& b) {
    return px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h;
}

void toast(const char* msg) {
    strncpy(g_toast, msg, sizeof(g_toast) - 1);
    g_toast[sizeof(g_toast) - 1] = 0;
    g_toastUntil                 = millis() + 1500;
}

// fillArc con angoli in gradi "schermo" (0 = ore 3, senso orario), gestisce il passaggio per 0°
void fillArcWrap(LovyanGFX& c, int x, int y, int r0, int r1, float a0, float a1, uint32_t color) {
    while (a0 < 0) {
        a0 += 360;
        a1 += 360;
    }
    while (a0 >= 360) {
        a0 -= 360;
        a1 -= 360;
    }
    if (a1 <= 360) {
        c.fillArc(x, y, r0, r1, a0, a1, color);
    } else {
        c.fillArc(x, y, r0, r1, a0, 360, color);
        c.fillArc(x, y, r0, r1, 0, a1 - 360, color);
    }
}

float dirAngle(JoyDir d) {
    switch (d) {
        case JoyDir::E:  return 0;
        case JoyDir::NE: return 45;
        case JoyDir::N:  return 90;
        case JoyDir::NW: return 135;
        case JoyDir::W:  return 180;
        case JoyDir::SW: return 225;
        case JoyDir::S:  return 270;
        case JoyDir::SE: return 315;
        default:         return 0;
    }
}

// ----------------------------------------------------------------------------
//  Disegno
// ----------------------------------------------------------------------------
void drawHeader(LovyanGFX& c) {
    const ArmSnapshot& s = g_snap;
    c.fillRect(0, 0, SCREEN_W, HEADER_H, C_HEADER);

    // badge modalita'
    char badge[8];
    snprintf(badge, sizeof(badge), "M%u", s.mode + 1);
    c.fillRoundRect(4, 3, 30, 20, 5, s.paused ? (uint32_t)0xC02828 : modeColor(s.mode));
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(TFT_BLACK);
    c.drawString(badge, 19, 13);

    c.setTextDatum(textdatum_t::middle_left);
    c.setTextColor(C_TEXT);
    c.drawString(MODES[s.mode % NUM_MODES].name, 40, 13);

    // stato collegamenti
    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::middle_center);
    c.fillRoundRect(204, 5, 30, 16, 4, s.joyOk ? C_OK : C_ERR);
    c.setTextColor(TFT_WHITE);
    c.drawString("JOY", 219, 13);
    c.fillRoundRect(238, 5, 30, 16, 4, s.servoOk ? C_OK : C_ERR);
    c.drawString("SRV", 253, 13);

    // corrente assorbita dai servo
    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_right);
    if (s.currentValid) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%.2fA", s.currentA);
        c.setTextColor(s.currentA > 2.5f ? C_ERR : (s.currentA > 1.5f ? C_WARN : C_TEXT));
        c.drawString(buf, 316, 13);
    } else {
        c.setTextColor(C_DIM);
        c.drawString("--.-A", 316, 13);
    }
}

void drawJoystick(LovyanGFX& c) {
    const ArmSnapshot& s   = g_snap;
    const uint32_t     col = s.paused ? (uint32_t)0xFF3030 : modeColor(s.mode);

    c.fillCircle(JOY_CX, JOY_CY, JOY_R, C_PANEL);

    // settore della direzione attiva
    if (s.joyOk && s.dir != JoyDir::Center) {
        const float a = 360.f - dirAngle(s.dir);  // da angolo matematico ad angolo schermo
        fillArcWrap(c, JOY_CX, JOY_CY, JOY_R / 3, JOY_R - 2, a - 22.5f, a + 22.5f, dimColor(col, 0.45f));
    }

    // separatori degli 8 settori
    for (int k = 0; k < 8; ++k) {
        const float a  = (22.5f + k * 45.f) * DEG_TO_RAD;
        const float ca = cosf(a), sa = sinf(a);
        c.drawLine(JOY_CX + ca * JOY_R / 3, JOY_CY - sa * JOY_R / 3, JOY_CX + ca * (JOY_R - 2),
                   JOY_CY - sa * (JOY_R - 2), C_GRID);
    }
    c.drawCircle(JOY_CX, JOY_CY, JOY_R / 3, C_GRID);
    c.drawCircle(JOY_CX, JOY_CY, JOY_R, C_RING);
    c.drawCircle(JOY_CX, JOY_CY, JOY_R - 1, C_RING);

    // etichette assi
    c.setFont(&fonts::Font0);
    c.setTextColor(C_DIM);
    c.setTextDatum(textdatum_t::middle_center);
    c.drawString("SU", JOY_CX, JOY_CY - JOY_R + 9);
    c.drawString("GIU", JOY_CX, JOY_CY + JOY_R - 8);
    c.drawString("SX", JOY_CX - JOY_R + 10, JOY_CY);
    c.drawString("DX", JOY_CX + JOY_R - 10, JOY_CY);

    if (!s.joyOk) {
        c.setFont(&fonts::Font2);
        c.setTextColor(C_ERR);
        c.drawString("JOYSTICK", JOY_CX, JOY_CY - 10);
        c.drawString("NON TROVATO", JOY_CX, JOY_CY + 8);
        c.setFont(&fonts::Font0);
        c.drawString("I2C 0x63", JOY_CX, JOY_CY + 24);
    } else {
        // leva
        const float kr = JOY_R - 13;
        const int   px = JOY_CX + (int)lroundf(s.x * kr);
        const int   py = JOY_CY - (int)lroundf(s.y * kr);
        c.drawWideLine(JOY_CX, JOY_CY, px, py, 2.5f, dimColor(col, 0.8f));
        c.fillCircle(JOY_CX, JOY_CY, 4, C_DIM);
        c.fillCircle(px, py, 11, s.button ? (uint32_t)0xFFFFFF : col);
        c.drawCircle(px, py, 11, TFT_WHITE);
    }

    // testo direzione
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextDatum(textdatum_t::middle_center);
    const int ty = JOY_CY + JOY_R + 14;
    if (s.paused) {
        c.setTextColor(C_ERR);
        c.drawString("PAUSA", JOY_CX, ty);
    } else if (!s.joyOk) {
        c.setTextColor(C_DIM);
        c.drawString("---", JOY_CX, ty);
    } else if (!s.calibrated) {
        c.setTextColor(C_WARN);
        c.drawString("LASCIA LA LEVA", JOY_CX, ty);  // attende un centro valido
    } else {
        c.setTextColor(s.dir == JoyDir::Center ? C_DIM : col);
        c.drawString(Arm::dirName(s.dir), JOY_CX, ty);
    }

    // valori numerici
    char buf[40];
    c.setFont(&fonts::Font0);
    c.setTextColor(C_DIM);
    if (s.joyOk) {
        snprintf(buf, sizeof(buf), "X %+4d%%   Y %+4d%%", (int)lroundf(s.x * 100), (int)lroundf(s.y * 100));
        c.drawString(buf, JOY_CX, ty + 13);
    }
    // diagnostica: valori grezzi ADC, errori I2C joystick, contatore cicli di controllo
    snprintf(buf, sizeof(buf), "%u,%u e%lu #%lu", s.rawX, s.rawY, (unsigned long)s.joyErrors,
             (unsigned long)(s.loopCount % 100000));
    c.setTextColor(C_GRID);
    c.drawString(buf, JOY_CX, ty + 24);
}

void drawDegree(LovyanGFX& c, int x, int y, uint16_t color) { c.drawCircle(x, y, 2, color); }

void drawServoList(LovyanGFX& c) {
    const ArmSnapshot& s    = g_snap;
    const ModeConfig&  mode = MODES[s.mode % NUM_MODES];
    const uint32_t     col  = modeColor(s.mode);

    for (int i = 0; i < NUM_SERVOS && i < 5; ++i) {
        const ServoConfig& cfg = SERVOS[i];
        const int          y0  = LIST_Y + i * ROW_H;
        const bool         onX = mode.xServo == i;
        const bool         onY = mode.yServo == i;
        const bool         active = (onX || onY) && !s.paused;

        if (active) c.fillRoundRect(LIST_X, y0, LIST_W, ROW_H - 2, 5, dimColor(col, 0.22f));
        else c.fillRoundRect(LIST_X, y0, LIST_W, ROW_H - 2, 5, C_PANEL);

        // badge asse X / Y
        if (onX || onY) {
            c.fillRoundRect(LIST_X + 4, y0 + 3, 16, 15, 3, s.paused ? (uint32_t)0x606060 : col);
            c.setFont(&fonts::Font2);
            c.setTextDatum(textdatum_t::middle_center);
            c.setTextColor(TFT_BLACK);
            c.drawString(onX ? "X" : "Y", LIST_X + 12, y0 + 11);
        }

        // nome + canale
        c.setFont(&fonts::Font2);
        c.setTextDatum(textdatum_t::top_left);
        c.setTextColor(C_TEXT);
        c.drawString(cfg.name, LIST_X + 24, y0 + 3);
        const int nameW = c.textWidth(cfg.name);
        c.setFont(&fonts::Font0);
        c.setTextColor(C_DIM);
        char ch[8];
        snprintf(ch, sizeof(ch), "CH%u", cfg.channel);
        c.drawString(ch, LIST_X + 28 + nameW, y0 + 7);

        // valore + barra
        const int bx = LIST_X + 24, by = y0 + 22, bw = LIST_W - 30, bh = 6;
        c.fillRect(bx, by, bw, bh, C_BAR_BG);
        const uint32_t barCol = active ? col : (uint32_t)0x8890A8;
        char           val[12];
        c.setFont(&fonts::Font2);
        c.setTextDatum(textdatum_t::top_right);

        if (cfg.kind == ServoKind::Positional180) {
            const float deg = s.servo[i].value;
            // area consentita dai limiti software
            const int lx0 = bx + (int)(bw * cfg.minDeg / 180.f);
            const int lx1 = bx + (int)(bw * cfg.maxDeg / 180.f);
            c.drawFastHLine(lx0, by + bh, lx1 - lx0, C_GRID);
            c.fillRect(bx, by, (int)(bw * deg / 180.f), bh, barCol);
            const int hx = bx + (int)(bw * cfg.homeDeg / 180.f);
            c.drawFastVLine(hx, by - 2, bh + 4, TFT_WHITE);

            snprintf(val, sizeof(val), "%d", (int)lroundf(deg));
            c.setTextColor(C_TEXT);
            c.drawString(val, LIST_X + LIST_W - 9, y0 + 3);
            drawDegree(c, LIST_X + LIST_W - 5, y0 + 6, C_TEXT);
        } else {
            const float sp  = s.servo[i].value;
            const int   mid = bx + bw / 2;
            const int   len = (int)lroundf(fabsf(sp) * (bw / 2));
            if (sp >= 0) c.fillRect(mid, by, len, bh, barCol);
            else c.fillRect(mid - len, by, len, bh, barCol);
            c.drawFastVLine(mid, by - 2, bh + 4, TFT_WHITE);

            if (fabsf(sp) < 0.005f) {
                c.setTextColor(C_DIM);
                c.drawString("STOP", LIST_X + LIST_W - 4, y0 + 3);
            } else {
                snprintf(val, sizeof(val), "%+d%%", (int)lroundf(sp * 100));
                c.setTextColor(C_TEXT);
                c.drawString(val, LIST_X + LIST_W - 4, y0 + 3);
            }
        }
    }

    if (!s.servoOk) {
        // riquadro di errore con diagnostica del bus I2C
        const int y = LIST_Y + 30, h = 110;
        c.fillRoundRect(LIST_X + 4, y, LIST_W - 8, h, 6, C_ERRBOX);
        c.drawRoundRect(LIST_X + 4, y, LIST_W - 8, h, 6, C_ERR);
        c.setTextDatum(textdatum_t::top_center);
        c.setFont(&fonts::Font2);
        c.setTextColor(C_ERR);
        c.drawString("8SERVOS", LIST_X + LIST_W / 2, y + 8);
        c.drawString("NON TROVATO", LIST_X + LIST_W / 2, y + 26);
        c.setFont(&fonts::Font0);
        c.setTextColor(C_TEXT);
        c.drawString("indirizzo atteso 0x25", LIST_X + LIST_W / 2, y + 48);
        c.drawString("trovati su Port A:", LIST_X + LIST_W / 2, y + 64);
        char buf[64] = "";
        int  n       = 0;
        for (int k = 0; k < s.i2cFoundCount && n < (int)sizeof(buf) - 6; ++k) {
            n += snprintf(buf + n, sizeof(buf) - n, "%s%02X", k ? " " : "", s.i2cFound[k]);
        }
        c.setTextColor(C_WARN);
        c.drawString(s.i2cFoundCount ? buf : "nessuno", LIST_X + LIST_W / 2, y + 78);
    }
}

void drawButtons(LovyanGFX& c) {
    const ArmSnapshot& s       = g_snap;
    const bool         flashOn = millis() < g_flashUntil;
    const char*        labels[3] = {"MODO >", "HOME", s.paused ? "RIPRENDI" : "STOP"};

    for (int i = 0; i < 3; ++i) {
        const Button& b  = BUTTONS[i];
        uint16_t      bg = C_BTN;
        uint16_t      fg = C_TEXT;
        if (i == 1 && s.homing) {
            bg = C_WARN;
            fg = TFT_BLACK;
        }
        if (i == 2) bg = s.paused ? C_RESUME : C_STOP;
        if (flashOn && g_flashBtn == i) {
            bg = C_BTN_ON;
            fg = TFT_BLACK;
        }
        c.fillRoundRect(b.x, b.y, b.w, b.h, 8, bg);
        c.setFont(&fonts::FreeSansBold9pt7b);
        c.setTextDatum(textdatum_t::middle_center);
        c.setTextColor(fg);
        c.drawString(labels[i], b.x + b.w / 2, b.y + b.h / 2 + 1);
    }
}

void drawToast(LovyanGFX& c) {
    if (millis() >= g_toastUntil) return;
    c.setFont(&fonts::Font2);
    const int w = c.textWidth(g_toast) + 20;
    const int x = (SCREEN_W - w) / 2, y = 150;
    c.fillRoundRect(x, y, w, 26, 8, C_BTN_ON);
    c.setTextColor(TFT_BLACK);
    c.setTextDatum(textdatum_t::middle_center);
    c.drawString(g_toast, SCREEN_W / 2, y + 13);
}

// Il ciclo di controllo non avanza piu': lo dice chiaramente invece di mostrare dati vecchi.
uint32_t g_lastLoopCount    = 0;
uint32_t g_lastLoopChangeMs = 0;
bool     g_stalled          = false;

void drawStalled(LovyanGFX& c) {
    const int w = 240, h = 46, x = (SCREEN_W - w) / 2, y = 78;
    c.fillRoundRect(x, y, w, h, 8, C_ERR);
    c.setTextColor(TFT_WHITE);
    c.setTextDatum(textdatum_t::middle_center);
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.drawString("CONTROLLO BLOCCATO", SCREEN_W / 2, y + 16);
    c.setFont(&fonts::Font0);
    c.drawString("i servo non ricevono comandi", SCREEN_W / 2, y + 34);
}

void render() {
    LovyanGFX& c = g_canvasOk ? (LovyanGFX&)g_canvas : (LovyanGFX&)M5.Display;
    if (!g_canvasOk) M5.Display.startWrite();
    c.fillScreen(C_BG);
    drawHeader(c);
    drawJoystick(c);
    drawServoList(c);
    drawButtons(c);
    drawToast(c);
    if (g_stalled) drawStalled(c);
    if (g_canvasOk) g_canvas.pushSprite(0, 0);
    else M5.Display.endWrite();
}

// ----------------------------------------------------------------------------
//  Touch
// ----------------------------------------------------------------------------
void handleTouch() {
    const auto t = M5.Touch.getDetail();
    if (t.wasPressed()) {
        for (int i = 0; i < 3; ++i) {
            if (!inRect(t.x, t.y, BUTTONS[i])) continue;
            g_flashBtn   = i;
            g_flashUntil = millis() + 150;
            if (i == 0) Arm::requestNextMode();
            if (i == 1) Arm::requestHome();
            if (i == 2) Arm::requestTogglePause();
        }
    }
    // pressione lunga sul cerchio del joystick = ricalibra il centro
    if (t.wasHold()) {
        const int dx = t.x - JOY_CX, dy = t.y - JOY_CY;
        if (dx * dx + dy * dy <= JOY_R * JOY_R) {
            if (g_snap.joyOk) {
                Arm::requestRecalibrate();
                toast("Ricalibro il centro...");
            } else {
                toast("Joystick non collegato");
            }
        }
    }
}

}  // namespace

// ============================================================================
namespace Ui {

void showSplash(const char* line1, const char* line2) {
    auto& d = M5.Display;
    d.fillScreen(C_BG);
    d.setTextDatum(textdatum_t::middle_center);
    d.setFont(&fonts::FreeSansBold12pt7b);
    d.setTextColor(C_TEXT);
    d.drawString("BRACCIO ROBOTICO", SCREEN_W / 2, 90);
    d.setFont(&fonts::Font2);
    d.setTextColor(C_DIM);
    d.drawString(line1, SCREEN_W / 2, 130);
    d.setTextColor(C_WARN);
    d.drawString(line2, SCREEN_W / 2, 152);
}

void begin() {
    // sprite a schermo intero in PSRAM per un disegno senza sfarfallio
    g_canvas.setColorDepth(16);
    g_canvas.setPsram(true);
    g_canvasOk = g_canvas.createSprite(SCREEN_W, SCREEN_H) != nullptr;
    if (!g_canvasOk) {
        g_canvas.setColorDepth(8);
        g_canvas.setPsram(false);
        g_canvasOk = g_canvas.createSprite(SCREEN_W, SCREEN_H) != nullptr;
    }
    logPrintf("[UI] canvas %s\n", g_canvasOk ? "OK" : "non disponibile (disegno diretto)");
    M5.Touch.setHoldThresh(800);
    g_lastLoopChangeMs = millis();
}

void update() {
    handleTouch();
    const uint32_t now = millis();
    if (now - g_lastFrameMs < 33) return;  // ~30 fps max
    g_lastFrameMs = now;
    Arm::getSnapshot(g_snap);
    if (g_snap.loopCount != g_lastLoopCount) {
        g_lastLoopCount    = g_snap.loopCount;
        g_lastLoopChangeMs = now;
    }
    g_stalled = now - g_lastLoopChangeMs > 1000;  // nessun ciclo di controllo da 1 s
    render();
}

}  // namespace Ui
