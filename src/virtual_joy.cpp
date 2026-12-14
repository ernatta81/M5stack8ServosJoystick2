#include "virtual_joy.h"

#include <math.h>

#include "ui_style.h"

namespace {

using namespace UiStyle;

constexpr int HEADER_H = 26;

// due pad affiancati
constexpr int PAD_CX[NUM_JOY] = {80, 240};
constexpr int PAD_CY          = 120;
constexpr int PAD_R           = 58;          // raggio del pad
constexpr int KNOB_R          = 20;          // raggio della manopola
constexpr int TRAVEL          = PAD_R - 8;   // corsa massima del centro della manopola
constexpr int GRAB_R          = PAD_R + 14;  // un tocco che inizia entro questo raggio "prende" lo stick

constexpr int BTN_Y = 206;
constexpr int BTN_H = 30;

constexpr int NUM_BUTTONS = 4;
const Button  BUTTONS[NUM_BUTTONS] = {
    {4, BTN_Y, 75, BTN_H},    // MODO
    {83, BTN_Y, 75, BTN_H},   // HOME
    {162, BTN_Y, 75, BTN_H},  // STOP / RIPRENDI
    {241, BTN_Y, 75, BTN_H},  // ESCI
};

bool     g_open = false;
bool     g_waitRelease = false;  // dopo l'apertura: aspetta che tutte le dita siano sollevate
float    g_x[NUM_JOY] = {}, g_y[NUM_JOY] = {};  // posizione stick -1..+1
bool     g_held[NUM_JOY] = {};                  // dito sullo stick
int      g_flashBtn   = -1;
uint32_t g_flashUntil = 0;

const char* dirText(JoyDir d) {
    return d == JoyDir::Center ? "centro" : Arm::dirName(d);
}

// Nome del servo comandato da un asse nella modalita' attiva
const char* axisTarget(const SettingsData& set, uint8_t mode, int k, int a) {
    const int8_t ch = set.axis[mode % NUM_MODES][k][a];
    if (ch < 0 || ch >= NUM_CH) return "--";
    if ((ServoKind)set.servo[ch].kind == ServoKind::Unused) return "(non usato)";
    return Settings::channelName(ch);
}

void drawPad(LovyanGFX& c, int k, const ArmSnapshot& s, const SettingsData& set, uint32_t modeCol) {
    const int cx = PAD_CX[k];

    // titolo: J1 / J2 e direzione
    char title[32];
    snprintf(title, sizeof(title), "J%d  %s", k + 1, dirText(s.joy[k].dir));
    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(g_held[k] ? C_TEXT : C_DIM);
    c.drawString(title, cx, 42);

    // pad
    c.fillCircle(cx, PAD_CY, PAD_R, C_PANEL);
    c.drawCircle(cx, PAD_CY, PAD_R, C_RING);
    c.drawCircle(cx, PAD_CY, PAD_R - 1, C_RING);
    c.drawFastHLine(cx - PAD_R + 6, PAD_CY, 2 * PAD_R - 12, C_GRID);
    c.drawFastVLine(cx, PAD_CY - PAD_R + 6, 2 * PAD_R - 12, C_GRID);
    const int dz = (int)lroundf(TRAVEL * set.deadzonePct / 100.f);
    if (dz > 2) c.drawCircle(cx, PAD_CY, dz, C_GRID);  // zona morta

    // manopola
    const int kx = cx + (int)lroundf(g_x[k] * TRAVEL);
    const int ky = PAD_CY - (int)lroundf(g_y[k] * TRAVEL);
    if (g_held[k]) c.drawLine(cx, PAD_CY, kx, ky, modeCol);
    c.fillCircle(kx, ky, KNOB_R, g_held[k] ? modeCol : C_BTN);
    c.drawCircle(kx, ky, KNOB_R, C_RING);

    // servo comandati dagli assi nella modalita' attiva
    char line[40];
    c.setFont(&fonts::Font0);
    c.setTextColor(C_DIM);
    snprintf(line, sizeof(line), "SX/DX: %s", axisTarget(set, s.mode, k, 0));
    c.drawString(line, cx, 187);
    snprintf(line, sizeof(line), "SU/GIU: %s", axisTarget(set, s.mode, k, 1));
    c.drawString(line, cx, 198);
}

}  // namespace

namespace VirtualJoy {

void open() {
    for (int k = 0; k < NUM_JOY; ++k) {
        g_x[k] = g_y[k] = 0;
        g_held[k]       = false;
    }
    g_open        = true;
    g_waitRelease = true;  // il dito che ha premuto la voce del menu non deve muovere uno stick
    Arm::setVirtualJoy(true);
}

void close() {
    g_open = false;
    Arm::setVirtualJoy(false);  // gli stick tornano al centro; riprendono le leve fisiche
}

bool isOpen() { return g_open; }

void handleTouch() {
    if (!g_open) return;
    const int count = M5.Touch.getCount();
    if (g_waitRelease) {
        for (int k = 0; k < NUM_JOY; ++k) Arm::setVirtualStick(k, 0, 0);
        if (count == 0) g_waitRelease = false;
        return;
    }

    // stick: segue il dito che ha iniziato il tocco sul pad (anche se poi esce dal cerchio)
    for (int k = 0; k < NUM_JOY; ++k) {
        float x = 0, y = 0;
        bool  held = false;
        for (int i = 0; i < count; ++i) {
            const auto& t = M5.Touch.getDetail(i);
            if (!t.isPressed()) continue;
            const int bx = t.base_x - PAD_CX[k], by = t.base_y - PAD_CY;
            if (bx * bx + by * by > GRAB_R * GRAB_R) continue;
            x    = (float)(t.x - PAD_CX[k]) / TRAVEL;
            y    = (float)(PAD_CY - t.y) / TRAVEL;
            held = true;
            break;
        }
        const float m = sqrtf(x * x + y * y);
        if (m > 1.f) {
            x /= m;
            y /= m;
        }
        g_x[k]    = x;
        g_y[k]    = y;
        g_held[k] = held;
        Arm::setVirtualStick(k, x, y);  // aggiornato a ogni giro: se la UI si ferma, lo stick torna al centro
    }

    // tasti
    for (int i = 0; i < count; ++i) {
        const auto& t = M5.Touch.getDetail(i);
        if (!t.wasPressed()) continue;
        for (int b = 0; b < NUM_BUTTONS; ++b) {
            if (!inRect(t.x, t.y, BUTTONS[b])) continue;
            g_flashBtn   = b;
            g_flashUntil = millis() + 150;
            if (b == 0) Arm::requestNextMode();
            if (b == 1) Arm::requestHome();
            if (b == 2) Arm::requestTogglePause();
            if (b == 3) close();
        }
    }
}

void draw(LovyanGFX& c, const ArmSnapshot& s, const SettingsData& set) {
    const uint32_t modeCol = MODES[s.mode % NUM_MODES].ledColor;

    // intestazione: modalita', etichetta "JOY A VIDEO", stato unit servo
    c.fillRect(0, 0, SCREEN_W, HEADER_H, C_HEADER);
    char badge[8];
    snprintf(badge, sizeof(badge), "M%u", s.mode + 1);
    c.fillRoundRect(4, 3, 30, 20, 5, s.paused ? (uint32_t)0xC02828 : modeCol);
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(TFT_BLACK);
    c.drawString(badge, 19, 13);
    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_left);
    c.setTextColor(C_TEXT);
    c.drawString(MODES[s.mode % NUM_MODES].name, 40, 13);

    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::middle_center);
    c.fillRoundRect(190, 5, 84, 16, 4, C_ACCENT);
    c.setTextColor(TFT_WHITE);
    c.drawString("JOY A VIDEO", 232, 13);
    c.fillRoundRect(282, 5, 34, 16, 4, s.servoOk ? C_OK : C_ERR);
    c.drawString("SRV", 299, 13);

    for (int k = 0; k < NUM_JOY; ++k) drawPad(c, k, s, set, modeCol);

    // stato al centro, tra i due pad
    c.setFont(&fonts::Font2);
    c.setTextDatum(textdatum_t::middle_center);
    if (s.paused) {
        c.setTextColor(C_ERR);
        c.drawString("STOP", SCREEN_W / 2, PAD_CY);
    } else if (s.homing) {
        c.setTextColor(C_WARN);
        c.drawString("HOME", SCREEN_W / 2, PAD_CY);
    }

    // tasti
    const bool  flashOn = millis() < g_flashUntil;
    const char* labels[NUM_BUTTONS] = {"MODO >", "HOME", s.paused ? "RIPRENDI" : "STOP", "ESCI"};
    for (int b = 0; b < NUM_BUTTONS; ++b) {
        uint16_t bg = C_BTN, fg = C_TEXT;
        if (b == 1 && s.homing) {
            bg = C_WARN;
            fg = TFT_BLACK;
        }
        if (b == 2) bg = s.paused ? C_RESUME : C_STOP;
        if (b == 3) bg = C_ACCENT;
        if (flashOn && g_flashBtn == b) {
            bg = C_BTN_ON;
            fg = TFT_BLACK;
        }
        drawButton(c, BUTTONS[b], labels[b], bg, fg);
    }
}

}  // namespace VirtualJoy
