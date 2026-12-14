#include "menu.h"

#include <math.h>
#include <string.h>

#include "config.h"
#include "settings.h"
#include "ui.h"
#include "unit_8servos.h"
#include "virtual_joy.h"
#include "ui_style.h"

namespace {

using namespace UiStyle;

// ----------------------------------------------------------------------------
//  Layout
// ----------------------------------------------------------------------------
enum Page : uint8_t { P_SERVO, P_JOY, P_AXES, P_IMU, P_SYS, NUM_PAGES };
const char* const PAGE_NAMES[NUM_PAGES] = {"SERVO", "JOY", "ASSI", "IMU", "SIST."};

constexpr int TAB_H   = 28;
constexpr int TAB_W   = 53;                 // 5 pagine + ESCI
constexpr int SEL_Y   = 32;                 // riga di selezione (canale / modalita')
constexpr int SEL_H   = 30;
constexpr int ROW_H   = 34;
constexpr int LIST_X  = 4;
constexpr int LIST_W  = 286;
constexpr int SCROLL_X = 292;               // colonna con le frecce di scorrimento
constexpr int SCROLL_W = 26;

const Button BTN_PREV  = {4, SEL_Y, 44, SEL_H};
const Button BTN_NEXT  = {272, SEL_Y, 44, SEL_H};
const Button BTN_EXIT  = {5 * TAB_W + 2, 0, SCREEN_W - 5 * TAB_W - 3, TAB_H};
const Button DLG_NO    = {52, 150, 100, 32};
const Button DLG_YES   = {168, 150, 100, 32};

// ----------------------------------------------------------------------------
//  Voci del menu
// ----------------------------------------------------------------------------
enum ItemId : uint8_t {
    // servo (canale selezionato)
    S_KIND, S_APPLY, S_SPEED, S_MIN, S_MAX, S_HOME, S_AUTOHOME, S_INVERT, S_SPAN, S_STOP,
    // joystick
    J_INVX, J_INVY, J_SWAP, J_DEAD = J_INVX + 3 * NUM_JOY, J_EXPO, J_VIRTUAL,
    // assi (modalita' selezionata): A_AXIS + k*2 + a
    A_AXIS, A_LAST = A_AXIS + NUM_JOY * 2 - 1,
    // IMU
    I_STATUS, I_EN, I_SOURCE, I_PITCH, I_ROLL, I_SENS, I_FILT, I_INVP, I_INVR,
    // sistema
    Y_INFO, Y_CTRL, Y_ADDR, Y_HOMING, Y_HOMESPEED, Y_REVERT, Y_FACTORY, Y_BOARD,
};

enum class Kind : uint8_t { Value, Action, Info };

struct Item {
    uint8_t     id;
    Kind        kind;
    const char* label;
    bool        repeat;  // tenendo premuto -/+ il valore continua a cambiare
};

constexpr int MAX_ITEMS = 12;

bool         g_open      = false;
Page         g_page      = P_SERVO;
int          g_ch        = 0;  // canale selezionato (pagina SERVO)
int          g_mode      = 0;  // modalita' selezionata (pagina ASSI)
int          g_scroll    = 0;
SettingsData g_edit;
ArmSnapshot  g_snap;
bool         g_confirmFactory = false;

// ripetizione dei tasti -/+ tenuti premuti
int      g_rptId    = -1;
int      g_rptDelta = 0;
uint32_t g_rptStart = 0;
uint32_t g_rptNext  = 0;

int  g_previewId = -1;  // voce min/max/HOME che sta muovendo il servo in anteprima

// Il cambio di tipo di un canale si applica solo con APPLICA: scorrendo i tipi con -/+
// il servo non riceve impulsi sbagliati (es. un 180 trattato per un attimo come 360).
int  g_pendingKind = -1;  // -1 = nessun cambio in sospeso per il canale g_ch

const char* kindName(uint8_t k) {
    return k == (uint8_t)ServoKind::Positional180   ? "servo 180 gradi"
         : k == (uint8_t)ServoKind::Continuous360 ? "servo 360 (continuo)"
                                                   : "non usato";
}

// ----------------------------------------------------------------------------
//  Elenco voci per pagina
// ----------------------------------------------------------------------------
int buildItems(Item* it) {
    int n = 0;
    auto add = [&](uint8_t id, Kind k, const char* label, bool repeat = false) {
        if (n < MAX_ITEMS) it[n++] = Item{id, k, label, repeat};
    };
    switch (g_page) {
        case P_SERVO: {
            const ServoKind kd = (ServoKind)g_edit.servo[g_ch].kind;
            add(S_KIND, Kind::Value, "Tipo");
            if (g_pendingKind >= 0) {
                static char applyLabel[40];
                snprintf(applyLabel, sizeof(applyLabel), "APPLICA: %s", kindName((uint8_t)g_pendingKind));
                add(S_APPLY, Kind::Action, applyLabel);
            }
            if (kd == ServoKind::Positional180) {
                add(S_SPEED, Kind::Value, "Velocita' massima", true);
                add(S_MIN, Kind::Value, "Limite minimo", true);
                add(S_MAX, Kind::Value, "Limite massimo", true);
                add(S_HOME, Kind::Value, "Posizione HOME", true);
                add(S_AUTOHOME, Kind::Value, "Ritorno automatico in HOME");
                add(S_INVERT, Kind::Value, "Verso invertito");
            } else if (kd == ServoKind::Continuous360) {
                add(S_SPAN, Kind::Value, "Velocita' massima", true);
                add(S_STOP, Kind::Value, "Impulso di fermo", true);
                add(S_INVERT, Kind::Value, "Verso invertito");
            }
            break;
        }
        case P_JOY: {
            static const char* labels[NUM_JOY][3] = {
                {"J1 inverti X (SX/DX)", "J1 inverti Y (SU/GIU)", "J1 scambia X e Y"},
                {"J2 inverti X (SX/DX)", "J2 inverti Y (SU/GIU)", "J2 scambia X e Y"}};
            for (int k = 0; k < NUM_JOY; ++k)
                for (int a = 0; a < 3; ++a) add(J_INVX + k * 3 + a, Kind::Value, labels[k][a]);
            add(J_DEAD, Kind::Value, "Zona morta al centro", true);
            add(J_EXPO, Kind::Value, "Precisione al centro (expo)", true);
            add(J_VIRTUAL, Kind::Action, "JOYSTICK A VIDEO (touch)");
            break;
        }
        case P_AXES: {
            static const char* labels[NUM_JOY][2] = {{"J1 asse X (SX/DX)", "J1 asse Y (SU/GIU)"},
                                                     {"J2 asse X (SX/DX)", "J2 asse Y (SU/GIU)"}};
            for (int k = 0; k < NUM_JOY; ++k)
                for (int a = 0; a < 2; ++a) add(A_AXIS + k * 2 + a, Kind::Value, labels[k][a]);
            break;
        }
        case P_IMU:
            add(I_STATUS, Kind::Info, "Stato IMU");
            add(I_EN, Kind::Value, "Comando con l'IMU");
            add(I_SOURCE, Kind::Value, "Quale IMU");
            add(I_PITCH, Kind::Value, "Avanti/indietro muove");
            add(I_ROLL, Kind::Value, "Laterale muove");
            add(I_SENS, Kind::Value, "Sensibilita'", true);
            add(I_FILT, Kind::Value, "Filtro anti-tremolio", true);
            add(I_INVP, Kind::Value, "Inverti avanti/indietro");
            add(I_INVR, Kind::Value, "Inverti laterale");
            break;
        case P_SYS:
            add(Y_INFO, Kind::Info, "Impostazioni");
            add(Y_CTRL, Kind::Value, "Controller servo");
            if (g_edit.servoModel == CTRL_8SERVOS2)
                add(Y_ADDR, Kind::Value, "Indirizzo I2C 8Servos2", true);
            else if (ctrlIsChain(g_edit.servoModel))
                add(Y_ADDR, Kind::Value, "Posizione nella catena", true);
            add(Y_HOMING, Kind::Action, "HOMING (servo 180 in HOME)");
            add(Y_HOMESPEED, Kind::Value, "Velocita' HOMING", true);
            add(Y_REVERT, Kind::Action, "ANNULLA modifiche non salvate");
            add(Y_FACTORY, Kind::Action, "VALORI DI FABBRICA (config.h)");
            add(Y_BOARD, Kind::Info, "Scheda");
            break;
        default: break;
    }
    return n;
}

int listTop() { return (g_page == P_SERVO || g_page == P_AXES) ? SEL_Y + SEL_H + 4 : SEL_Y; }
int visibleRows() { return (SCREEN_H - listTop()) / ROW_H; }

// ----------------------------------------------------------------------------
//  Testo dei valori
// ----------------------------------------------------------------------------
const char* onOff(uint8_t v) { return v ? "SI" : "NO"; }

// testo di un canale assegnato; avvisa se il canale non e' del tipo adatto (viene ignorato)
void channelText(int ch, char* buf, size_t len, bool need180 = false) {
    if (ch < 0) {
        snprintf(buf, len, "nessuno");
        return;
    }
    const uint8_t k   = g_edit.servo[ch].kind;
    const bool    bad = k == (uint8_t)ServoKind::Unused || (need180 && k != (uint8_t)ServoKind::Positional180);
    snprintf(buf, len, "CH%d %s%s", ch, Settings::channelName(ch), bad ? " (ignorato)" : "");
}

void valueText(uint8_t id, char* buf, size_t len) {
    const ServoSettings& s = g_edit.servo[g_ch];
    switch (id) {
        case S_KIND:
            if (g_pendingKind >= 0) snprintf(buf, len, "%s -> %s", kindName(s.kind), kindName((uint8_t)g_pendingKind));
            else snprintf(buf, len, "%s", kindName(s.kind));
            return;
        case S_SPEED: snprintf(buf, len, "%u gradi/s", s.speedDegS); return;
        case S_MIN: snprintf(buf, len, "%u gradi", s.minDeg); return;
        case S_MAX: snprintf(buf, len, "%u gradi", s.maxDeg); return;
        case S_HOME: snprintf(buf, len, "%u gradi", s.homeDeg); return;
        case S_AUTOHOME: snprintf(buf, len, "%s", onOff(s.autoHome)); return;
        case S_INVERT: snprintf(buf, len, "%s", onOff(s.invert)); return;
        case S_SPAN: snprintf(buf, len, "+-%u us", s.spanUs); return;
        case S_STOP: snprintf(buf, len, "%u us", s.stopUs); return;
        case J_DEAD: snprintf(buf, len, "%u %%", g_edit.deadzonePct); return;
        case J_EXPO: snprintf(buf, len, "%u %%", g_edit.expoPct); return;
        case I_STATUS:
            if (!g_edit.imu.enabled) snprintf(buf, len, "comando disattivato");
            else if (!g_snap.imuOk) snprintf(buf, len, "NON collegata");
            else snprintf(buf, len, "avanti %+d  lat %+d gradi", (int)lroundf(g_snap.imuPitch),
                          (int)lroundf(g_snap.imuRoll));
            return;
        case I_EN: snprintf(buf, len, "%s", onOff(g_edit.imu.enabled)); return;
        case I_SOURCE:
            if (g_edit.imu.source == (uint8_t)ImuSource::Internal)
                snprintf(buf, len, "interna della scheda%s", M5.Imu.isEnabled() ? "" : " (NON presente)");
            else if (Arm::portAIsChain()) snprintf(buf, len, "esterna: Port A occupata");
            else snprintf(buf, len, "IMU Unit esterna (0x%02X)", IMU_I2C_ADDR);
            return;
        case I_PITCH: channelText(g_edit.imu.pitchCh, buf, len, true); return;
        case I_ROLL: channelText(g_edit.imu.rollCh, buf, len, true); return;
        case I_SENS: snprintf(buf, len, "x%u.%u", g_edit.imu.sensX10 / 10, g_edit.imu.sensX10 % 10); return;
        case I_FILT: snprintf(buf, len, "%u (1 = nessuno)", g_edit.imu.filter); return;
        case I_INVP: snprintf(buf, len, "%s", onOff(g_edit.imu.invertPitch)); return;
        case I_INVR: snprintf(buf, len, "%s", onOff(g_edit.imu.invertRoll)); return;
        case Y_INFO:
            snprintf(buf, len, "%s", Settings::dirty()             ? "modifiche da salvare (con ESCI)"
                                     : Settings::loadedFromFlash() ? "salvate in memoria interna"
                                                                   : "valori di fabbrica");
            return;
        case Y_HOMESPEED: snprintf(buf, len, "%u gradi/s", g_edit.homeSpeedDegS); return;
        case Y_CTRL:
            snprintf(buf, len, "%s", g_edit.servoModel == CTRL_8SERVOS2       ? "8Servos2 I2C (Port A)"
                                     : g_edit.servoModel == CTRL_CHAIN_PORT_C ? "8Servos2 Chain (Port C)"
                                     : g_edit.servoModel == CTRL_CHAIN_PORT_A ? "8Servos2 Chain (Port A)"
                                                                              : "8Servos I2C (Port A)");
            return;
        case Y_ADDR:
            if (ctrlIsChain(g_edit.servoModel))
                snprintf(buf, len, "%u%s", g_edit.servoAddr, g_edit.servoAddr == 1 ? " (prima unit)" : "");
            else snprintf(buf, len, "0x%02X (selettore su %X)", g_edit.servoAddr, g_edit.servoAddr - SERVO8_ADDR_MIN);
            return;
        case Y_BOARD: {
            const auto b = M5.getBoard();
            snprintf(buf, len, "%s", b == m5::board_t::board_M5StackCore2     ? "M5Stack Core2"
                                     : b == m5::board_t::board_M5StackCoreS3SE ? "M5Stack CoreS3 SE"
                                     : b == m5::board_t::board_M5StackCoreS3   ? "M5Stack CoreS3"
                                                                                : "altra scheda M5Stack");
            return;
        }
        default: break;
    }
    if (id >= J_INVX && id < J_INVX + 3 * NUM_JOY) {
        const JoySettings& j = g_edit.joy[(id - J_INVX) / 3];
        const int          a = (id - J_INVX) % 3;
        snprintf(buf, len, "%s", onOff(a == 0 ? j.invertX : a == 1 ? j.invertY : j.swapXY));
        return;
    }
    if (id >= A_AXIS && id <= A_LAST) {
        const int k = (id - A_AXIS) / 2, a = (id - A_AXIS) % 2;
        channelText(g_edit.axis[g_mode][k][a], buf, len);
        return;
    }
    buf[0] = 0;
}

// ----------------------------------------------------------------------------
//  Modifica dei valori
// ----------------------------------------------------------------------------
template <typename T>
void step(T& v, int delta, int lo, int hi) {
    int x = (int)v + delta;
    v     = (T)(x < lo ? lo : (x > hi ? hi : x));
}

// prossimo canale nella lista "nessuno, canali validi..." (filtro: solo 180 o qualsiasi usato)
int8_t cycleChannel(int8_t cur, int delta, bool only180) {
    for (int n = 0; n <= NUM_CH; ++n) {
        cur = (int8_t)(cur + delta);
        if (cur < -1) cur = NUM_CH - 1;
        if (cur >= NUM_CH) cur = -1;
        if (cur == -1) return cur;
        const uint8_t k = g_edit.servo[cur].kind;
        if (only180 ? k == (uint8_t)ServoKind::Positional180 : k != (uint8_t)ServoKind::Unused) return cur;
    }
    return -1;
}

void commit() {
    Settings::set(g_edit);
    Settings::get(g_edit);  // con le regole di coerenza applicate
}

void stopPreview() {
    if (g_previewId < 0) return;
    g_previewId = -1;
    Arm::setPreview(-1, 0);
}

void adjust(uint8_t id, int d) {
    ServoSettings& s = g_edit.servo[g_ch];
    switch (id) {
        case S_KIND: {
            // solo scelta: si applica con APPLICA (non usato -> 180 -> 360 -> non usato)
            const int cur = g_pendingKind >= 0 ? g_pendingKind : s.kind;
            const int k   = (cur + (d > 0 ? 1 : 2)) % 3;
            g_pendingKind = (k == s.kind) ? -1 : k;
            stopPreview();
            return;
        }
        case S_SPEED: step(s.speedDegS, d * 5, 10, 360); break;
        case S_MIN: step(s.minDeg, d, 0, s.maxDeg - 1); if (s.homeDeg < s.minDeg) s.homeDeg = s.minDeg; break;
        case S_MAX: step(s.maxDeg, d, s.minDeg + 1, 180); if (s.homeDeg > s.maxDeg) s.homeDeg = s.maxDeg; break;
        case S_HOME: step(s.homeDeg, d, s.minDeg, s.maxDeg); break;
        case S_AUTOHOME: s.autoHome = !s.autoHome; break;
        case S_INVERT: s.invert = !s.invert; break;
        case S_SPAN: step(s.spanUs, d * 10, 50, 1000); break;
        case S_STOP: step(s.stopUs, d, 1300, 1700); break;
        case J_DEAD: step(g_edit.deadzonePct, d, 0, 30); break;
        case J_EXPO: step(g_edit.expoPct, d * 5, 0, 100); break;
        case I_EN: g_edit.imu.enabled = !g_edit.imu.enabled; break;
        case I_SOURCE: g_edit.imu.source = g_edit.imu.source ? 0 : 1; break;
        case Y_CTRL:
            // 8Servos -> 8Servos2 -> Chain Port C -> Chain Port A (e indietro);
            // indirizzo di fabbrica del nuovo modello
            g_edit.servoModel = (uint8_t)((g_edit.servoModel + CTRL_COUNT + (d > 0 ? 1 : -1)) % CTRL_COUNT);
            g_edit.servoAddr  = ctrlIsChain(g_edit.servoModel) ? CHAIN_ID_MIN : SERVO8_I2C_ADDR;
            if ((g_edit.servoModel == CTRL_CHAIN_PORT_A) != Arm::portAIsChain())
                Ui::toast(Arm::portAIsChain() ? "Port A torna I2C: riavvio all'uscita"
                                              : "Port A diventa seriale: riavvio all'uscita", 2500);
            break;
        case Y_ADDR:
            if (ctrlIsChain(g_edit.servoModel)) step(g_edit.servoAddr, d, CHAIN_ID_MIN, CHAIN_ID_MAX);
            else step(g_edit.servoAddr, d, SERVO8_ADDR_MIN, SERVO8_ADDR_MAX);
            break;
        case I_PITCH:
            g_edit.imu.pitchCh = cycleChannel(g_edit.imu.pitchCh, d, true);
            if (g_edit.imu.pitchCh >= 0 && g_edit.imu.rollCh == g_edit.imu.pitchCh) g_edit.imu.rollCh = -1;
            break;
        case I_ROLL:
            g_edit.imu.rollCh = cycleChannel(g_edit.imu.rollCh, d, true);
            if (g_edit.imu.rollCh >= 0 && g_edit.imu.pitchCh == g_edit.imu.rollCh) g_edit.imu.pitchCh = -1;
            break;
        case I_SENS: step(g_edit.imu.sensX10, d, 5, 30); break;
        case I_FILT: step(g_edit.imu.filter, d, 1, 10); break;
        case I_INVP: g_edit.imu.invertPitch = !g_edit.imu.invertPitch; break;
        case I_INVR: g_edit.imu.invertRoll = !g_edit.imu.invertRoll; break;
        case Y_HOMESPEED: step(g_edit.homeSpeedDegS, d * 5, 10, 180); break;
        default:
            if (id >= J_INVX && id < J_INVX + 3 * NUM_JOY) {
                JoySettings& j = g_edit.joy[(id - J_INVX) / 3];
                const int    a = (id - J_INVX) % 3;
                if (a == 0) j.invertX = !j.invertX;
                else if (a == 1) j.invertY = !j.invertY;
                else j.swapXY = !j.swapXY;
            } else if (id >= A_AXIS && id <= A_LAST) {
                const int k = (id - A_AXIS) / 2, a = (id - A_AXIS) % 2;
                int8_t&   v = g_edit.axis[g_mode][k][a];
                v           = cycleChannel(v, d, false);
                // un servo su un solo asse per modalita': lo toglie dall'asse precedente
                for (int k2 = 0; k2 < NUM_JOY; ++k2)
                    for (int a2 = 0; a2 < 2; ++a2)
                        if ((k2 != k || a2 != a) && v >= 0 && g_edit.axis[g_mode][k2][a2] == v)
                            g_edit.axis[g_mode][k2][a2] = -1;
            }
            break;
    }
    commit();

    // anteprima: regolando min / max / HOME il servo va lentamente a quel valore
    if (id == S_MIN || id == S_MAX || id == S_HOME) {
        const ServoSettings& c = g_edit.servo[g_ch];
        g_previewId            = id;
        Arm::setPreview(g_ch, id == S_MIN ? c.minDeg : id == S_MAX ? c.maxDeg : c.homeDeg);
    } else {
        stopPreview();
    }
}

void close();

void action(uint8_t id) {
    stopPreview();
    switch (id) {
        case J_VIRTUAL:
            close();  // salva le modifiche come ESCI
            VirtualJoy::open();
            break;
        case S_APPLY:
            if (g_pendingKind >= 0) {
                g_edit.servo[g_ch].kind = (uint8_t)g_pendingKind;
                g_pendingKind           = -1;
                commit();
                Ui::toast("Tipo del canale cambiato", 1500);
            }
            break;
        case Y_HOMING:
            Arm::requestHome();
            Ui::toast("HOMING in corso", 1500);
            break;
        case Y_REVERT:
            Settings::revert();
            Settings::get(g_edit);
            Ui::toast("Modifiche annullate", 1500);
            break;
        case Y_FACTORY: g_confirmFactory = true; break;
        default: break;
    }
}

void setPage(Page p) {
    stopPreview();
    g_pendingKind = -1;
    g_page   = p;
    g_scroll = 0;
    g_rptId  = -1;
}

void close() {
    stopPreview();
    g_pendingKind = -1;
    g_open  = false;
    g_rptId = -1;
    Arm::setMenuActive(false);
    bool saved = true;
    if (Settings::dirty()) {
        saved = Settings::save();
        Ui::toast(saved ? "Impostazioni salvate" : "ERRORE: impostazioni non salvate", 2500);
    }
    // il controller scelto cambia l'uso della Port A (I2C <-> seriale Chain): riavvio
    SettingsData cur;
    Settings::get(cur);
    if (saved && (cur.servoModel == CTRL_CHAIN_PORT_A) != Arm::portAIsChain()) {
        Ui::toast("Port A cambia uso: riavvio...", 3000);
        Ui::scheduleRestart(1500);
    }
}

// ----------------------------------------------------------------------------
//  Disegno
// ----------------------------------------------------------------------------
void drawArrow(LovyanGFX& c, const Button& b, bool left, uint16_t col) {
    const int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    c.fillRoundRect(b.x, b.y, b.w, b.h, 6, C_BTN);
    if (left) c.fillTriangle(cx + 6, cy - 8, cx + 6, cy + 8, cx - 6, cy, col);
    else c.fillTriangle(cx - 6, cy - 8, cx - 6, cy + 8, cx + 6, cy, col);
}

void drawTabs(LovyanGFX& c) {
    c.fillRect(0, 0, SCREEN_W, TAB_H, C_HEADER);
    for (int p = 0; p < NUM_PAGES; ++p) {
        const Button b = {p * TAB_W + 1, 2, TAB_W - 2, TAB_H - 4};
        const bool   on = p == g_page;
        c.fillRoundRect(b.x, b.y, b.w, b.h, 5, on ? C_ACCENT : C_BTN);
        c.setFont(&fonts::Font2);
        c.setTextDatum(textdatum_t::middle_center);
        c.setTextColor(C_TEXT);
        c.drawString(PAGE_NAMES[p], b.x + b.w / 2, b.y + b.h / 2);
    }
    const Button e = {BTN_EXIT.x, 2, BTN_EXIT.w, TAB_H - 4};
    c.fillRoundRect(e.x, e.y, e.w, e.h, 5, C_RESUME);
    c.setTextColor(C_TEXT);
    c.drawString("ESCI", e.x + e.w / 2, e.y + e.h / 2);
}

void drawSelector(LovyanGFX& c) {
    if (g_page != P_SERVO && g_page != P_AXES) return;
    drawArrow(c, BTN_PREV, true, C_TEXT);
    drawArrow(c, BTN_NEXT, false, C_TEXT);
    char buf[40];
    if (g_page == P_SERVO) snprintf(buf, sizeof(buf), "CH%d  %s", g_ch, Settings::channelName(g_ch));
    else snprintf(buf, sizeof(buf), "M%d  %s", g_mode + 1, MODES[g_mode].name);
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextDatum(textdatum_t::middle_center);
    c.setTextColor(g_page == P_AXES ? (uint32_t)MODES[g_mode].ledColor : (uint32_t)0xEBEEF5);
    c.drawString(buf, SCREEN_W / 2, SEL_Y + SEL_H / 2 + 1);
}

Button minusBtn(int y) { return Button{200, y + 3, 42, ROW_H - 6}; }
Button plusBtn(int y) { return Button{246, y + 3, 42, ROW_H - 6}; }
Button actionBtn(int y) { return Button{LIST_X, y + 3, LIST_W - 2, ROW_H - 6}; }
Button scrollUpBtn() { return Button{SCROLL_X, listTop(), SCROLL_W, visibleRows() * ROW_H / 2 - 2}; }
Button scrollDnBtn() {
    const int h = visibleRows() * ROW_H / 2 - 2;
    return Button{SCROLL_X, listTop() + visibleRows() * ROW_H - h - 2, SCROLL_W, h};
}

void drawItems(LovyanGFX& c) {
    Item      it[MAX_ITEMS];
    const int n    = buildItems(it);
    const int top  = listTop();
    const int rows = visibleRows();
    if (g_scroll > n - rows) g_scroll = n > rows ? n - rows : 0;

    char buf[48];
    for (int r = 0; r < rows && g_scroll + r < n; ++r) {
        const Item& item = it[g_scroll + r];
        const int   y    = top + r * ROW_H;
        if (item.kind == Kind::Action) {
            const uint16_t bg = item.id == Y_FACTORY ? C_STOP : item.id == S_APPLY ? C_WARN : C_BTN;
            drawButton(c, actionBtn(y), item.label, bg, item.id == S_APPLY ? (uint16_t)TFT_BLACK : C_TEXT);
            continue;
        }
        c.fillRoundRect(LIST_X, y + 1, LIST_W - 2, ROW_H - 2, 5, C_PANEL);
        // etichetta (piccola) + valore (grande)
        c.setTextDatum(textdatum_t::top_left);
        c.setFont(&fonts::Font0);
        c.setTextColor(C_DIM);
        c.drawString(item.label, LIST_X + 6, y + 4);
        valueText(item.id, buf, sizeof(buf));
        c.setFont(&fonts::Font2);
        const bool preview = item.id == g_previewId;
        c.setTextColor(preview ? C_WARN : C_TEXT);
        c.drawString(buf, LIST_X + 6, y + 15);
        if (item.kind == Kind::Value) {
            const bool held = g_rptId == item.id;
            drawButton(c, minusBtn(y), "-", held && g_rptDelta < 0 ? C_BTN_ON : C_BTN,
                       held && g_rptDelta < 0 ? (uint16_t)TFT_BLACK : C_TEXT);
            drawButton(c, plusBtn(y), "+", held && g_rptDelta > 0 ? C_BTN_ON : C_BTN,
                       held && g_rptDelta > 0 ? (uint16_t)TFT_BLACK : C_TEXT);
        }
    }

    // frecce di scorrimento se le voci non stanno tutte nella pagina
    if (n > rows) {
        const Button up = scrollUpBtn(), dn = scrollDnBtn();
        const uint16_t cu = g_scroll > 0 ? C_TEXT : C_GRID, cd = g_scroll < n - rows ? C_TEXT : C_GRID;
        c.fillRoundRect(up.x, up.y, up.w, up.h, 6, C_BTN);
        c.fillRoundRect(dn.x, dn.y, dn.w, dn.h, 6, C_BTN);
        const int ux = up.x + up.w / 2, uy = up.y + up.h / 2, dy = dn.y + dn.h / 2;
        c.fillTriangle(ux - 8, uy + 5, ux + 8, uy + 5, ux, uy - 7, cu);
        c.fillTriangle(ux - 8, dy - 5, ux + 8, dy - 5, ux, dy + 7, cd);
    }

    // note in fondo alla pagina
    c.setFont(&fonts::Font0);
    c.setTextDatum(textdatum_t::bottom_left);
    c.setTextColor(C_DIM);
    if (g_page == P_SERVO && n < rows && (ServoKind)g_edit.servo[g_ch].kind == ServoKind::Positional180) {
        c.drawString("Regolando min/max/HOME il servo si sposta", LIST_X + 2, SCREEN_H - 2);
    } else if (g_page == P_AXES && g_edit.imu.enabled) {
        c.drawString("Con l'IMU attiva, i suoi servo ignorano i joystick", LIST_X + 2, SCREEN_H - 2);
    }
}

void drawConfirm(LovyanGFX& c) {
    const int x = 30, y = 60, w = 260, h = 132;
    c.fillRoundRect(x, y, w, h, 10, C_HEADER);
    c.drawRoundRect(x, y, w, h, 10, C_ERR);
    c.setTextDatum(textdatum_t::top_center);
    c.setFont(&fonts::FreeSansBold9pt7b);
    c.setTextColor(C_WARN);
    c.drawString("VALORI DI FABBRICA?", SCREEN_W / 2, y + 10);
    c.setFont(&fonts::Font2);
    c.setTextColor(C_TEXT);
    c.drawString("Tutte le impostazioni tornano", SCREEN_W / 2, y + 36);
    c.drawString("ai valori di config.h", SCREEN_W / 2, y + 54);
    drawButton(c, DLG_NO, "ANNULLA", C_BTN, C_TEXT);
    drawButton(c, DLG_YES, "CONFERMA", C_STOP, C_TEXT);
}

}  // namespace

// ============================================================================
namespace Menu {

void open() {
    Settings::get(g_edit);
    g_open           = true;
    g_confirmFactory = false;
    g_rptId          = -1;
    g_scroll         = 0;
    g_previewId      = -1;
    g_pendingKind    = -1;
    Arm::setMenuActive(true);
}

bool isOpen() { return g_open; }

void handleTouch(const m5::Touch_Class::touch_detail_t& t) {
    const uint32_t now = millis();

    if (g_confirmFactory) {
        if (t.wasPressed()) {
            if (inRect(t.x, t.y, DLG_YES)) {
                SettingsData d;
                Settings::factory(d);
                Settings::set(d);
                Settings::get(g_edit);
                g_confirmFactory = false;
                Ui::toast("Valori di fabbrica (salvati con ESCI)", 2500);
            } else if (inRect(t.x, t.y, DLG_NO)) {
                g_confirmFactory = false;
            }
        }
        return;
    }

    // ripetizione dei tasti -/+ tenuti premuti (sempre piu' veloce)
    if (g_rptId >= 0) {
        if (!t.isPressed()) {
            g_rptId = -1;
        } else if (now >= g_rptNext) {
            adjust((uint8_t)g_rptId, g_rptDelta);
            g_rptNext = now + (now - g_rptStart > 1500 ? 40 : 110);
        }
    }

    if (!t.wasPressed()) return;

    // schede in alto
    if (t.y < TAB_H) {
        if (inRect(t.x, t.y, BTN_EXIT)) {
            close();
            return;
        }
        const int p = t.x / TAB_W;
        if (p >= 0 && p < NUM_PAGES) setPage((Page)p);
        return;
    }

    // selettore canale / modalita'
    if (g_page == P_SERVO || g_page == P_AXES) {
        const int d = inRect(t.x, t.y, BTN_PREV) ? -1 : inRect(t.x, t.y, BTN_NEXT) ? 1 : 0;
        if (d) {
            stopPreview();
            g_scroll      = 0;
            g_pendingKind = -1;
            if (g_page == P_SERVO) g_ch = (g_ch + d + NUM_CH) % NUM_CH;
            else g_mode = (g_mode + d + NUM_MODES) % NUM_MODES;
            return;
        }
    }

    Item      it[MAX_ITEMS];
    const int n    = buildItems(it);
    const int rows = visibleRows();

    // scorrimento
    if (n > rows) {
        if (inRect(t.x, t.y, scrollUpBtn())) {
            if (g_scroll > 0) g_scroll--;
            return;
        }
        if (inRect(t.x, t.y, scrollDnBtn())) {
            if (g_scroll < n - rows) g_scroll++;
            return;
        }
    }

    // voci
    const int top = listTop();
    for (int r = 0; r < rows && g_scroll + r < n; ++r) {
        const Item& item = it[g_scroll + r];
        const int   y    = top + r * ROW_H;
        if (item.kind == Kind::Action) {
            if (inRect(t.x, t.y, actionBtn(y))) action(item.id);
            continue;
        }
        if (item.kind != Kind::Value) continue;
        const int d = inRect(t.x, t.y, minusBtn(y)) ? -1 : inRect(t.x, t.y, plusBtn(y)) ? 1 : 0;
        if (!d) continue;
        adjust(item.id, d);
        if (item.repeat) {
            g_rptId    = item.id;
            g_rptDelta = d;
            g_rptStart = now;
            g_rptNext  = now + 400;
        }
        return;
    }
}

void draw(LovyanGFX& c, const ArmSnapshot& snap) {
    g_snap = snap;
    drawTabs(c);
    drawSelector(c);
    drawItems(c);
    if (g_confirmFactory) drawConfirm(c);
}

}  // namespace Menu
