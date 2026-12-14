#include "ui.h"

#include <M5Unified.h>
#include <math.h>

#include "arm.h"
#include "config.h"
#include "menu.h"
#include "virtual_joy.h"
#include "serial_log.h"
#include "settings.h"
#include "ui_style.h"
#include "unit_8servos.h"

namespace {

using namespace UiStyle;

// ----------------------------------------------------------------------------
//  Layout e colori
// ----------------------------------------------------------------------------
constexpr int HEADER_H = 26;

// due cerchi joystick affiancati nella meta' sinistra
constexpr int JOY_CX[NUM_JOY] = {40, 121};
constexpr int JOY_CY          = 68;
constexpr int JOY_R           = 35;

constexpr int LIST_X   = 164;  // pannello servo
constexpr int LIST_Y   = 29;
constexpr int LIST_W   = 152;
constexpr int SRV_LIST_H   = 175;  // altezza disponibile per l'elenco dei servo

// finestra di conferma per il cambio di indirizzo del joystick 2
constexpr int DLG_X = 14, DLG_Y = 34, DLG_W = 292, DLG_H = 166;

constexpr int BTN_Y = 206;
constexpr int BTN_H = 30;

M5Canvas    g_canvas(&M5.Display);
bool        g_canvasOk = false;
ArmSnapshot  g_snap;
SettingsData g_set;  // impostazioni attuali (rilette a ogni fotogramma)

uint32_t g_lastFrameMs  = 0;
uint32_t g_restartAt    = 0;  // riavvio programmato (0 = nessuno)
int      g_flashBtn     = -1;
uint32_t g_flashUntil   = 0;
char     g_toast[48]    = "";
uint32_t g_toastUntil   = 0;

bool     g_dialogOpen      = false;  // finestra "imposta joystick 2" aperta
uint32_t g_dialogUntil     = 0;
bool     g_addrPending     = false;  // in attesa dell'esito del cambio indirizzo
uint8_t  g_addrSeqAtReq    = 0;
uint32_t g_addrPendingFrom = 0;

constexpr int NUM_BUTTONS = 4;
const Button  BUTTONS[NUM_BUTTONS] = {
    {4, BTN_Y, 75, BTN_H},    // MODO
    {83, BTN_Y, 75, BTN_H},   // HOME
    {162, BTN_Y, 75, BTN_H},  // STOP / RIPRENDI
    {241, BTN_Y, 75, BTN_H},  // MENU impostazioni
};
const Button DLG_CANCEL  = {DLG_X + 12, DLG_Y + DLG_H - 42, 126, 32};
const Button DLG_CONFIRM = {DLG_X + DLG_W - 138, DLG_Y + DLG_H - 42, 126, 32};

// Colore RGB888 della modalita' attiva e sua versione scurita
uint32_t modeColor(uint8_t mode) { return MODES[mode % NUM_MODES].ledColor; }

uint32_t dimColor(uint32_t rgb, float f) {
    const uint32_t r = (uint32_t)(((rgb >> 16) & 0xFF) * f);
    const uint32_t g = (uint32_t)(((rgb >> 8) & 0xFF) * f);
    const uint32_t b = (uint32_t)((rgb & 0xFF) * f);
    return (r << 16) | (g << 8) | b;
}

void toast(const char* msg, uint32_t ms = 1500) {
    strncpy(g_toast, msg, sizeof(g_toast) - 1);
    g_toast[sizeof(g_toast) - 1] = 0;
    g_toastUntil                 = millis() + ms;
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

// nomi brevi delle direzioni (i cerchi sono piccoli)
const char* dirShort(JoyDir d) {
    switch (d) {
        case JoyDir::N:  return "SU";
        case JoyDir::NE: return "SU-DX";
        case JoyDir::E:  return "DX";
        case JoyDir::SE: return "GIU-DX";
        case JoyDir::S:  return "GIU";
        case JoyDir::SW: return "GIU-SX";
        case JoyDir::W:  return "SX";
        case JoyDir::NW: return "SU-SX";
        default:         return "CENTRO";
    }
}

// Asse che comanda il canale ch nella modalita' attiva: "1X", "2Y"... (nullptr = nessuno)
const char* axisLabel(uint8_t mode, int ch, int* joyOut) {
    static const char* labels[NUM_JOY][2] = {{"1X", "1Y"}, {"2X", "2Y"}};
    for (int k = 0; k < NUM_JOY; ++k) {
        for (int a = 0; a < 2; ++a) {
            if (g_set.axis[mode % NUM_MODES][k][a] == ch) {
                if (joyOut) *joyOut = k;
                return labels[k][a];
            }
        }
    }
    return nullptr;
}

bool imuChannel(int ch) {
    return g_set.imu.enabled && ch >= 0 && (ch == g_set.imu.pitchCh || ch == g_set.imu.rollCh);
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

    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_left);
    c.setTextColor(C_TEXT);
    c.drawString(MODES[s.mode % NUM_MODES].name, 40, 13);

    // IMU (solo se abilitata): verde = sta comandando, giallo = collegata, rosso = non trovata
    if (g_set.imu.enabled) {
        c.setFont(&fonts::Font0);
        c.setTextDatum(textdatum_t::middle_center);
        const uint16_t bg = !s.imuOk ? C_ERR : (s.imuActive ? C_OK : C_WARN);
        c.fillRoundRect(132, 5, 28, 16, 4, bg);
        c.setTextColor(bg == C_WARN ? TFT_BLACK : TFT_WHITE);
        c.drawString("IMU", 146, 13);
    }

    // stato collegamenti (giallo = joystick collegato ma centro non ancora calibrato)
    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(TFT_WHITE);
    for (int k = 0; k < NUM_JOY; ++k) {
        const JoyStatus& j  = s.joy[k];
        const int        px = 164 + k * 28;
        c.fillRoundRect(px, 5, 24, 16, 4, !j.ok ? C_ERR : (j.calibrated ? C_OK : C_WARN));
        c.setTextColor(j.ok && !j.calibrated ? TFT_BLACK : TFT_WHITE);
        c.drawString(k == 0 ? "J1" : "J2", px + 12, 13);
    }
    c.fillRoundRect(220, 5, 30, 16, 4, s.servoOk ? C_OK : C_ERR);
    c.setTextColor(TFT_WHITE);
    c.drawString("SRV", 235, 13);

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

void drawJoystick(LovyanGFX& c, int k) {
    const ArmSnapshot& s   = g_snap;
    const JoyStatus&   j   = s.joy[k];
    const int          cx  = JOY_CX[k];
    const int          cy  = JOY_CY;
    const uint32_t     col = s.paused ? (uint32_t)0xFF3030 : modeColor(s.mode);

    c.fillCircle(cx, cy, JOY_R, C_PANEL);

    // settore della direzione attiva
    if (j.ok && j.dir != JoyDir::Center) {
        const float a = 360.f - dirAngle(j.dir);  // da angolo matematico ad angolo schermo
        fillArcWrap(c, cx, cy, JOY_R / 3, JOY_R - 2, a - 22.5f, a + 22.5f, dimColor(col, 0.45f));
    }

    // separatori degli 8 settori
    for (int n = 0; n < 8; ++n) {
        const float a  = (22.5f + n * 45.f) * DEG_TO_RAD;
        const float ca = cosf(a), sa = sinf(a);
        c.drawLine(cx + ca * JOY_R / 3, cy - sa * JOY_R / 3, cx + ca * (JOY_R - 2), cy - sa * (JOY_R - 2), C_GRID);
    }
    c.drawCircle(cx, cy, JOY_R / 3, C_GRID);
    c.drawCircle(cx, cy, JOY_R, C_RING);
    c.drawCircle(cx, cy, JOY_R - 1, C_RING);

    // etichetta J1 / J2 in alto a sinistra del cerchio
    c.fillRoundRect(cx - JOY_R - 2, 29, 18, 13, 3, j.ok ? col : (uint32_t)0xDC3232);  // RGB888 (C_ERR e' RGB565)
    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(TFT_BLACK);
    c.drawString(k == 0 ? "J1" : "J2", cx - JOY_R + 7, 36);

    char buf[32];
    if (!j.ok && s.portAChain) {
        // la Port A fa da seriale per la 8Servos2 Chain: i Joystick2 I2C non si possono usare
        c.setFont(&fonts::Font0);
        c.setTextColor(C_DIM);
        c.drawString("PORT A", cx, cy - 6);
        c.drawString("= CHAIN", cx, cy + 6);
        if (k == 0) {
            const int ty = JOY_CY + JOY_R + 11;
            c.setTextColor(C_WARN);
            c.drawString("usa MENU > JOY", cx + 40, ty + 2);
            c.drawString("JOYSTICK A VIDEO", cx + 40, ty + 14);
        }
        return;
    }
    if (!j.ok) {
        c.setFont(&fonts::Font2);
        c.setTextColor(C_ERR);
        c.drawString("NON", cx, cy - 9);
        c.drawString("TROVATO", cx, cy + 7);
        c.setFont(&fonts::Font0);
        snprintf(buf, sizeof(buf), "0x%02X", JOY_ADDR[k]);
        c.drawString(buf, cx, cy + 22);
    } else {
        // leva
        const float kr = JOY_R - 9;
        const int   px = cx + (int)lroundf(j.x * kr);
        const int   py = cy - (int)lroundf(j.y * kr);
        c.drawWideLine(cx, cy, px, py, 2.f, dimColor(col, 0.8f));
        c.fillCircle(cx, cy, 3, C_DIM);
        c.fillCircle(px, py, 7, j.button ? (uint32_t)0xFFFFFF : col);
        c.drawCircle(px, py, 7, TFT_WHITE);
    }

    // testo direzione / stato
    const int ty = JOY_CY + JOY_R + 11;
    c.setTextDatum(textdatum_t::middle_center);
    c.setFont(&fonts::Font2);
    if (!j.ok) {
        c.setTextColor(C_DIM);
        c.drawString("---", cx, ty);
        c.setFont(&fonts::Font0);
        if (k == 1) {  // suggerimento per impostare l'indirizzo del joystick 2
            c.setTextColor(C_WARN);
            c.drawString("nuovo? tieni", cx, ty + 14);
            c.drawString("premuto il", cx, ty + 25);
            c.drawString("cerchio J2", cx, ty + 36);
        }
        return;
    }
    if (s.paused) {
        c.setTextColor(C_ERR);
        c.drawString("PAUSA", cx, ty);
    } else if (!j.calibrated) {
        c.setFont(&fonts::Font0);
        c.setTextColor(C_WARN);
        c.drawString("LASCIA LA", cx, ty - 5);
        c.drawString("LEVA", cx, ty + 5);
    } else {
        c.setTextColor(j.dir == JoyDir::Center ? C_DIM : col);
        c.drawString(dirShort(j.dir), cx, ty);
    }

    // valori numerici + diagnostica (valori grezzi ADC, errori I2C)
    c.setFont(&fonts::Font0);
    c.setTextColor(C_DIM);
    snprintf(buf, sizeof(buf), "X%+4d Y%+4d", (int)lroundf(j.x * 100), (int)lroundf(j.y * 100));
    c.drawString(buf, cx, ty + 15);
    c.setTextColor(C_GRID);
    snprintf(buf, sizeof(buf), "%u,%u", j.rawX, j.rawY);
    c.drawString(buf, cx, ty + 26);
    snprintf(buf, sizeof(buf), "e%lu", (unsigned long)j.errors);
    c.drawString(buf, cx, ty + 37);
}

// legenda dei comandi e contatore dei cicli di controllo (deve aumentare)
void drawJoyFooter(LovyanGFX& c) {
    char buf[16];
    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(C_DIM);
    c.drawString("pulsante: click=MODO", 80, 172);
    c.drawString("tenuto=HOME", 80, 183);
    snprintf(buf, sizeof(buf), "#%lu", (unsigned long)(g_snap.loopCount % 100000));
    c.setTextColor(C_GRID);
    c.drawString(buf, 80, 196);
}

void drawDegree(LovyanGFX& c, int x, int y, uint16_t color) { c.drawCircle(x, y, 2, color); }

void drawServoList(LovyanGFX& c) {
    const ArmSnapshot& s   = g_snap;
    const uint32_t     col = s.paused ? (uint32_t)0x606060 : modeColor(s.mode);

    // solo i canali usati; con piu' di 6 servo le righe diventano compatte
    int used[NUM_CH], n = 0;
    for (int ch = 0; ch < NUM_CH; ++ch) {
        if (g_set.servo[ch].kind != (uint8_t)ServoKind::Unused) used[n++] = ch;
    }
    const bool compact = n > 6;
    const int  rowH    = compact ? SRV_LIST_H / 8 : 29;

    if (n == 0) {
        c.setFont(&fonts::Font2);
        c.setTextDatum(textdatum_t::middle_center);
        c.setTextColor(C_DIM);
        c.drawString("nessun servo attivo", LIST_X + LIST_W / 2, LIST_Y + 60);
        c.drawString("(MENU > SERVO)", LIST_X + LIST_W / 2, LIST_Y + 80);
    }

    for (int r = 0; r < n; ++r) {
        const int            ch  = used[r];
        const ServoSettings& cfg = g_set.servo[ch];
        const bool           p180 = cfg.kind == (uint8_t)ServoKind::Positional180;
        const int            y0  = LIST_Y + r * rowH;
        int                  joy = -1;
        // IMU collegata: comanda lei questo servo; se manca, lo comandano i joystick
        const bool           byImu = imuChannel(ch) && p180 && s.imuOk;
        const char*          ax  = byImu ? "IMU" : axisLabel(s.mode, ch, &joy);
        // attivo = comandato in questo momento (joystick collegato e calibrato o IMU attiva)
        const bool active = !s.paused && !s.menuActive &&
                            (byImu ? s.imuActive : (ax && s.joy[joy].ok && s.joy[joy].calibrated));

        c.fillRoundRect(LIST_X, y0, LIST_W, rowH - 2, 5, active ? dimColor(col, 0.22f) : (uint32_t)0x1A1E2A);

        // colonna sinistra: badge dell'asse (1X..2Y, IMU) e/o numero di canale
        char chs[8];
        snprintf(chs, sizeof(chs), "CH%d", ch);
        c.setFont(&fonts::Font0);
        c.setTextDatum(textdatum_t::middle_center);
        if (ax) {
            c.fillRoundRect(LIST_X + 2, y0 + 2, 22, 12, 3, active ? col : (uint32_t)0x606060);
            c.setTextColor(TFT_BLACK);
            c.drawString(ax, LIST_X + 13, y0 + 8);
        }
        if (!compact || !ax) {
            c.setTextColor(C_DIM);
            c.drawString(chs, LIST_X + 13, compact ? y0 + 8 : y0 + 21);
        }

        // nome
        c.setFont(&fonts::Font2);
        c.setTextDatum(textdatum_t::top_left);
        c.setTextColor(C_TEXT);
        c.drawString(Settings::channelName(ch), LIST_X + 27, y0 + 1);
        if (cfg.autoHome && p180) {  // piccolo segno: ritorno automatico in HOME
            const int nameW = c.textWidth(Settings::channelName(ch));
            c.setFont(&fonts::Font0);
            c.setTextColor(C_WARN);
            c.drawString("A", LIST_X + 30 + nameW, y0 + 4);
            c.setFont(&fonts::Font2);
        }

        // valore + barra
        const int      bx = LIST_X + 27, by = compact ? y0 + 16 : y0 + 19, bw = LIST_W - 33;
        const int      bh = compact ? 3 : 5;
        const uint32_t barCol = active ? col : (uint32_t)0x8890A8;
        char           val[12];
        c.fillRect(bx, by, bw, bh, C_BAR_BG);
        c.setTextDatum(textdatum_t::top_right);

        if (p180) {
            const float deg = s.servo[ch].value;
            // area consentita dai limiti software
            const int lx0 = bx + (int)(bw * cfg.minDeg / 180.f);
            const int lx1 = bx + (int)(bw * cfg.maxDeg / 180.f);
            if (!compact) c.drawFastHLine(lx0, by + bh, lx1 - lx0, C_GRID);
            c.fillRect(bx, by, (int)(bw * deg / 180.f), bh, barCol);
            const int hx = bx + (int)(bw * cfg.homeDeg / 180.f);
            c.drawFastVLine(hx, by - 2, bh + 4, TFT_WHITE);

            snprintf(val, sizeof(val), "%d", (int)lroundf(deg));
            c.setTextColor(C_TEXT);
            c.drawString(val, LIST_X + LIST_W - 9, y0 + 1);
            drawDegree(c, LIST_X + LIST_W - 5, y0 + 4, C_TEXT);
        } else {
            const float sp  = s.servo[ch].value;
            const int   mid = bx + bw / 2;
            const int   len = (int)lroundf(fabsf(sp) * (bw / 2));
            if (sp >= 0) c.fillRect(mid, by, len, bh, barCol);
            else c.fillRect(mid - len, by, len, bh, barCol);
            c.drawFastVLine(mid, by - 2, bh + 4, TFT_WHITE);

            if (fabsf(sp) < 0.005f) {
                c.setTextColor(C_DIM);
                c.drawString("STOP", LIST_X + LIST_W - 4, y0 + 1);
            } else {
                snprintf(val, sizeof(val), "%+d%%", (int)lroundf(sp * 100));
                c.setTextColor(C_TEXT);
                c.drawString(val, LIST_X + LIST_W - 4, y0 + 1);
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
        const bool chain = ctrlIsChain(g_set.servoModel);
        c.drawString(g_set.servoModel == CTRL_8SERVOS ? "8SERVOS" : chain ? "8SERVOS2 CHAIN" : "8SERVOS2",
                     LIST_X + LIST_W / 2, y + 8);
        c.drawString("NON TROVATO", LIST_X + LIST_W / 2, y + 26);
        c.setFont(&fonts::Font0);
        c.setTextColor(C_TEXT);
        char exp[32];
        if (chain)
            snprintf(exp, sizeof(exp), "%s, posizione %u", g_set.servoModel == CTRL_CHAIN_PORT_A ? "Port A" : "Port C",
                     g_set.servoAddr);
        else snprintf(exp, sizeof(exp), "indirizzo atteso 0x%02X", g_set.servoAddr);
        c.drawString(exp, LIST_X + LIST_W / 2, y + 48);
        if (s.restartNeeded) {
            c.setTextColor(C_WARN);
            c.drawString("Port A cambia uso:", LIST_X + LIST_W / 2, y + 64);
            c.drawString("esci dal menu (riavvio)", LIST_X + LIST_W / 2, y + 78);
        } else if (chain) {
            c.drawString("nessuna risposta seriale", LIST_X + LIST_W / 2, y + 64);
            c.setTextColor(C_WARN);
            c.drawString("RX/TX provati nei 2 versi", LIST_X + LIST_W / 2, y + 78);
        } else {
            c.drawString("trovati su Port A:", LIST_X + LIST_W / 2, y + 64);
            char buf[64] = "";
            int  m       = 0;
            for (int k = 0; k < s.i2cFoundCount && m < (int)sizeof(buf) - 6; ++k) {
                m += snprintf(buf + m, sizeof(buf) - m, "%s%02X", k ? " " : "", s.i2cFound[k]);
            }
            c.setTextColor(C_WARN);
            c.drawString(s.i2cFoundCount ? buf : "nessuno", LIST_X + LIST_W / 2, y + 78);
        }
        c.setTextColor(C_DIM);
        c.drawString("modello/indirizzo: MENU > SIST.", LIST_X + LIST_W / 2, y + 94);
    }
}

void drawButtons(LovyanGFX& c) {
    const ArmSnapshot& s       = g_snap;
    const bool         flashOn = millis() < g_flashUntil;
    const char*        labels[NUM_BUTTONS] = {"MODO >", "HOME", s.paused ? "RIPRENDI" : "STOP", "MENU"};

    for (int i = 0; i < NUM_BUTTONS; ++i) {
        uint16_t bg = C_BTN;
        uint16_t fg = C_TEXT;
        if (i == 1 && s.homing) {
            bg = C_WARN;
            fg = TFT_BLACK;
        }
        if (i == 2) bg = s.paused ? C_RESUME : C_STOP;
        if (i == 3) bg = C_ACCENT;
        if (flashOn && g_flashBtn == i) {
            bg = C_BTN_ON;
            fg = TFT_BLACK;
        }
        drawButton(c, BUTTONS[i], labels[i], bg, fg);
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

void drawDialog(LovyanGFX& c) {
    c.fillRoundRect(DLG_X, DLG_Y, DLG_W, DLG_H, 10, C_HEADER);
    c.drawRoundRect(DLG_X, DLG_Y, DLG_W, DLG_H, 10, C_WARN);
    c.setTextDatum(textdatum_t::top_center);
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextColor(C_WARN);
    c.drawString("IMPOSTA JOYSTICK 2", SCREEN_W / 2, DLG_Y + 8);

    char buf[48];
    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::top_left);
    c.setTextColor(C_TEXT);
    const int x = DLG_X + 12;
    snprintf(buf, sizeof(buf), "1. Scollega il joystick 1 (0x%02X)", JOY1_I2C_ADDR);
    c.drawString(buf, x, DLG_Y + 32);
    c.drawString("2. Collega SOLO il joystick nuovo", x, DLG_Y + 50);
    snprintf(buf, sizeof(buf), "3. CONFERMA: 0x%02X diventa 0x%02X", JOY1_I2C_ADDR, JOY2_I2C_ADDR);
    c.drawString(buf, x, DLG_Y + 68);
    c.setTextColor(C_DIM);
    c.drawString("L'indirizzo resta salvato nel joystick.", x, DLG_Y + 90);

    const Button* btns[2]   = {&DLG_CANCEL, &DLG_CONFIRM};
    const char*   labels[2] = {"ANNULLA", "CONFERMA"};
    for (int i = 0; i < 2; ++i) {
        const Button& b = *btns[i];
        c.fillRoundRect(b.x, b.y, b.w, b.h, 8, i ? C_RESUME : C_BTN);
        c.setFont(&fonts::FreeSansBold9pt7b);
        c.setTextDatum(textdatum_t::middle_center);
        c.setTextColor(C_TEXT);
        c.drawString(labels[i], b.x + b.w / 2, b.y + b.h / 2 + 1);
    }
}

void render() {
    LovyanGFX& c = g_canvasOk ? (LovyanGFX&)g_canvas : (LovyanGFX&)M5.Display;
    if (!g_canvasOk) M5.Display.startWrite();
    c.fillScreen(C_BG);
    if (VirtualJoy::isOpen()) {
        VirtualJoy::draw(c, g_snap, g_set);
        drawToast(c);
        if (g_stalled) drawStalled(c);
        if (g_canvasOk) g_canvas.pushSprite(0, 0);
        else M5.Display.endWrite();
        return;
    }
    if (Menu::isOpen()) {
        Menu::draw(c, g_snap);
        drawToast(c);
        if (g_stalled) drawStalled(c);
        if (g_canvasOk) g_canvas.pushSprite(0, 0);
        else M5.Display.endWrite();
        return;
    }
    drawHeader(c);
    for (int k = 0; k < NUM_JOY; ++k) drawJoystick(c, k);
    drawJoyFooter(c);
    drawServoList(c);
    drawButtons(c);
    if (g_dialogOpen) drawDialog(c);
    drawToast(c);
    if (g_stalled) drawStalled(c);
    if (g_canvasOk) g_canvas.pushSprite(0, 0);
    else M5.Display.endWrite();
}

// ----------------------------------------------------------------------------
//  Touch
// ----------------------------------------------------------------------------
void handleTouch() {
    if (VirtualJoy::isOpen()) {
        VirtualJoy::handleTouch();
        return;
    }
    const auto t = M5.Touch.getDetail();

    if (Menu::isOpen()) {
        Menu::handleTouch(t);
        return;
    }

    // finestra di conferma aperta: risponde solo ai suoi due tasti
    if (g_dialogOpen) {
        if (millis() > g_dialogUntil) g_dialogOpen = false;
        if (t.wasPressed()) {
            if (inRect(t.x, t.y, DLG_CANCEL)) {
                g_dialogOpen = false;
            } else if (inRect(t.x, t.y, DLG_CONFIRM)) {
                g_dialogOpen      = false;
                g_addrPending     = true;
                g_addrSeqAtReq    = g_snap.addrSeq;
                g_addrPendingFrom = millis();
                Arm::requestSetJoy2Address();
                toast("Cambio indirizzo...", 3000);
            }
        }
        return;
    }

    if (t.wasPressed()) {
        for (int i = 0; i < NUM_BUTTONS; ++i) {
            if (!inRect(t.x, t.y, BUTTONS[i])) continue;
            g_flashBtn   = i;
            g_flashUntil = millis() + 150;
            if (i == 0) Arm::requestNextMode();
            if (i == 1) Arm::requestHome();
            if (i == 2) Arm::requestTogglePause();
            if (i == 3) Menu::open();
        }
    }
    // pressione lunga su un cerchio: ricalibra il centro di quel joystick;
    // sul cerchio J2 non collegato apre la procedura per impostarne l'indirizzo
    if (t.wasHold()) {
        for (int k = 0; k < NUM_JOY; ++k) {
            const int dx = t.x - JOY_CX[k], dy = t.y - JOY_CY;
            if (dx * dx + dy * dy > JOY_R * JOY_R) continue;
            if (g_snap.portAChain) {
                toast("Port A usata dalla Chain");
            } else if (g_snap.joy[k].ok) {
                Arm::requestRecalibrate(k);
                toast(k == 0 ? "Ricalibro il centro J1..." : "Ricalibro il centro J2...");
            } else if (k == 1) {
                g_dialogOpen  = true;
                g_dialogUntil = millis() + 30000;
            } else {
                toast("Joystick 1 non collegato");
            }
        }
    }
}

// Mostra l'esito del cambio di indirizzo quando il task di controllo lo pubblica.
void checkAddrResult() {
    if (!g_addrPending) return;
    if (g_snap.addrSeq == g_addrSeqAtReq) {
        if (millis() - g_addrPendingFrom > 5000) {
            g_addrPending = false;
            toast("Nessuna risposta dal controllo", 3000);
        }
        return;
    }
    g_addrPending = false;
    switch (g_snap.addrResult) {
        case AddrResult::Ok:          toast("Fatto! Ora ricollega il joystick 1", 4000); break;
        case AddrResult::NoJoystick:  toast("Nessun joystick a 0x63", 3000); break;
        case AddrResult::AlreadySet:  toast("Joystick 2 (0x64) gia' presente", 3000); break;
        default:                      toast("Cambio indirizzo non riuscito", 3000); break;
    }
}

}  // namespace

// ============================================================================
namespace Ui {

void toast(const char* msg, uint32_t ms) { ::toast(msg, ms); }

void scheduleRestart(uint32_t ms) { g_restartAt = millis() + ms; if (!g_restartAt) g_restartAt = 1; }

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
    if (g_restartAt && (int32_t)(now - g_restartAt) >= 0) {
        logPrintf("[SYS] riavvio\n");
        delay(50);
        ESP.restart();
    }
    if (now - g_lastFrameMs < 33) return;  // ~30 fps max
    g_lastFrameMs = now;
    Arm::getSnapshot(g_snap);
    Settings::get(g_set);
    if (g_snap.loopCount != g_lastLoopCount) {
        g_lastLoopCount    = g_snap.loopCount;
        g_lastLoopChangeMs = now;
    }
    g_stalled = now - g_lastLoopChangeMs > 1000;  // nessun ciclo di controllo da 1 s
    checkAddrResult();
    render();
}

}  // namespace Ui
