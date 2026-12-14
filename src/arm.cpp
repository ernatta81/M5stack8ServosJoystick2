#include "arm.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <math.h>

#include <algorithm>
#include <atomic>

#include "imu_mpu6886.h"
#include "joystick2.h"
#include "serial_log.h"
#include "settings.h"
#include "unit_8servos.h"

namespace {

// ----------------------------------------------------------------------------
//  Stato interno (posseduto dal task di controllo)
// ----------------------------------------------------------------------------
enum : uint32_t {
    CMD_NEXT_MODE = 1u << 0,
    CMD_HOME      = 1u << 1,
    CMD_PAUSE     = 1u << 2,
    CMD_SET_ADDR  = 1u << 3,
    CMD_IMU_ZERO  = 1u << 4,
    CMD_RECAL0    = 1u << 5,  // + indice del joystick
};

std::atomic<uint32_t> g_cmds{0};
SemaphoreHandle_t     g_mutex = nullptr;
ArmSnapshot           g_shared;  // copia pubblicata per la UI (protetta da g_mutex)
ArmSnapshot           g_state;   // stato di lavoro del task di controllo

Unit8Servos g_servos;
ImuMpu6886  g_imu;

// impostazioni in uso (copia locale, aggiornata quando cambia Settings::revision())
SettingsData g_set;
uint32_t     g_setRev = 0;

std::atomic<bool> g_menuActive{false};
std::atomic<int>  g_previewCh{-1};
std::atomic<int>  g_previewDeg{90};

// joystick a video: posizione impacchettata (x+1000) << 16 | (y+1000), in millesimi
std::atomic<bool>     g_virtualJoy{false};
std::atomic<uint32_t> g_virtPos[NUM_JOY];
std::atomic<uint32_t> g_virtStamp[NUM_JOY];

// Stato di lavoro di ogni joystick (posseduto dal task di controllo)
struct JoyRuntime {
    Joystick2 dev;
    // escursione della leva per lato (auto-adattiva)
    float    spanPosX = JOY_INITIAL_SPAN, spanNegX = JOY_INITIAL_SPAN;
    float    spanPosY = JOY_INITIAL_SPAN, spanNegY = JOY_INITIAL_SPAN;
    float    sx = 0, sy = 0;  // assi "sagomati" (zona morta + expo) usati per muovere i servo
    bool     btnPrev    = false;
    uint32_t btnDownMs  = 0;
    bool     longFired  = false;
    uint8_t  failStreak = 0;
    uint32_t ledSent    = 0xFFFFFFFF;
};
JoyRuntime g_jr[NUM_JOY];

struct JointRuntime {
    float    pos       = 90;  // gradi (servo 180°)
    float    speed     = 0;   // -1..+1 (servo 360°)
    uint16_t pulse     = 1500;
    uint16_t sentPulse = 0;   // 0 = mai inviato
};
JointRuntime g_joint[NUM_CH];

// IMU
uint8_t g_imuFailStreak = 0;
bool    g_imuWasActive  = false;
bool    g_imuRezero     = true;
bool    g_imuFiltValid  = false;
float   g_imuRefPitch = 0, g_imuRefRoll = 0;
float   g_imuBasePitchPos = 90, g_imuBaseRollPos = 90;

bool     g_portAChain       = false;  // deciso all'avvio: Port A = seriale per la Chain
uint8_t  g_servoFailStreak = 0;
uint32_t g_lastRetryMs     = 0;
uint32_t g_lastRefreshMs   = 0;
uint32_t g_lastCurrentMs   = 0;
uint32_t g_lastDebugMs     = 0;
uint32_t g_lastScanMs      = 0;
bool     g_scanPrinted     = false;

// ----------------------------------------------------------------------------
//  Utilita'
// ----------------------------------------------------------------------------
float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Controller scelto nel menu -> modello del driver
Unit8Servos::Model driverModel(uint8_t ctrl) {
    switch (ctrl) {
        case CTRL_8SERVOS2:     return Unit8Servos::MODEL_8SERVOS2;
        case CTRL_CHAIN_PORT_C:
        case CTRL_CHAIN_PORT_A: return Unit8Servos::MODEL_8SERVOS2_CHAIN;
        default:                return Unit8Servos::MODEL_8SERVOS;
    }
}

uint32_t scaleColor(uint32_t rgb, uint8_t brightness) {
    const uint32_t r = ((rgb >> 16) & 0xFF) * brightness / 255;
    const uint32_t g = ((rgb >> 8) & 0xFF) * brightness / 255;
    const uint32_t b = (rgb & 0xFF) * brightness / 255;
    return (r << 16) | (g << 8) | b;
}

// Normalizza la deviazione dal centro in -1..+1 adattando l'escursione massima.
float normAxis(int32_t dev, float& spanPos, float& spanNeg) {
    if (dev >= 0) {
        if (dev > spanPos) spanPos = (float)std::min<int32_t>(dev, 32767);
        return clampf(dev / spanPos, 0.f, 1.f);
    }
    if (-dev > spanNeg) spanNeg = (float)std::min<int32_t>(-dev, 32767);
    return clampf(dev / spanNeg, -1.f, 0.f);
}

float deadzone() { return g_set.deadzonePct / 100.f; }

// Zona morta + curva "expo" per avere precisione vicino al centro.
float shapeAxis(float v) {
    const float dz   = deadzone();
    const float expo = g_set.expoPct / 100.f;
    float       a    = fabsf(v);
    if (a < dz) return 0.f;
    a = (a - dz) / (1.f - dz);
    a = (1.f - expo) * a + expo * a * a * a;
    return copysignf(a, v);
}

ServoKind kindOf(int ch) { return (ServoKind)g_set.servo[ch].kind; }

// angolo riportato nell'intervallo -180..+180
float wrap180(float a) {
    while (a > 180.f) a -= 360.f;
    while (a < -180.f) a += 360.f;
    return a;
}

// muove pos verso target di al massimo step
float approach(float pos, float target, float step) {
    return pos + clampf(target - pos, -step, step);
}

JoyDir dirFromAngle(float angleDeg) {
    // 0 = destra (E), 90 = su (N), senso antiorario
    static const JoyDir sectors[8] = {JoyDir::E, JoyDir::NE, JoyDir::N, JoyDir::NW,
                                      JoyDir::W, JoyDir::SW, JoyDir::S, JoyDir::SE};
    int s = (int)floorf((angleDeg + 22.5f) / 45.f);
    s     = ((s % 8) + 8) % 8;
    return sectors[s];
}

uint16_t computePulse(int i) {
    const ServoSettings& c = g_set.servo[i];
    const JointRuntime&  j = g_joint[i];
    float us;
    if (kindOf(i) == ServoKind::Positional180) {
        // (il verso invertito agisce sui comandi, non sull'impulso: limiti e HOME restano reali)
        us = c.pulseMinUs + (float)(c.pulseMaxUs - c.pulseMinUs) * j.pos / 180.f;
    } else {
        const float s = c.invert ? -j.speed : j.speed;
        us            = c.stopUs + s * c.spanUs;
    }
    // (8Servos2: l'impulso viene arrotondato all'angolo intero che la unit puo' generare)
    return g_servos.quantize((uint16_t)lroundf(clampf(us, 400.f, 2600.f)));
}

void scanBus() {
    uint8_t found[sizeof(g_state.i2cFound)];
    uint8_t count = 0;
    for (uint8_t a = 0x08; a < 0x78; ++a) {
        if (M5.Ex_I2C.scanID(a, I2C_FREQ_HZ) && count < sizeof(found)) found[count++] = a;
        if ((a & 7) == 0) vTaskDelay(1);  // cede la CPU anche se il bus e' lento (watchdog)
    }
    const bool changed =
        count != g_state.i2cFoundCount || memcmp(found, g_state.i2cFound, count) != 0;
    memcpy(g_state.i2cFound, found, count);
    g_state.i2cFoundCount = count;
    if (!changed && g_scanPrinted) return;  // stampa solo quando il risultato cambia
    g_scanPrinted = true;

    char list[sizeof(g_state.i2cFound) * 5 + 1] = "";
    int  n = 0;
    for (uint8_t k = 0; k < g_state.i2cFoundCount; ++k) {
        n += snprintf(list + n, sizeof(list) - n, " 0x%02X", g_state.i2cFound[k]);
    }
    logPrintf("[I2C] Port A:%s\n", g_state.i2cFoundCount ? list : " nessun dispositivo");
}

// Legge il centro del joystick k (la leva NON deve essere toccata).
void calibrateCenter(int k) {
    JoyStatus&  st = g_state.joy[k];
    JoyRuntime& jr = g_jr[k];
    uint32_t    sx = 0, sy = 0;
    int         n  = 0;
    for (int i = 0; i < 16; ++i) {
        uint16_t x, y;
        if (jr.dev.readRaw(x, y)) {
            sx += x;
            sy += y;
            ++n;
        }
        delay(10);
    }
    // Finche' la calibrazione non riesce il joystick viene IGNORATO (nessun movimento non comandato).
    st.calibrated = false;
    if (n < 8) {
        logPrintf("[JOY%d] calibrazione fallita (lettura I2C), riprovo\n", k + 1);
        return;
    }
    const uint16_t cx = sx / n, cy = sy / n;
    // Se il valore e' troppo lontano dal centro teorico, la leva era probabilmente spostata.
    if (abs((int)cx - 32768) > 16000 || abs((int)cy - 32768) > 16000) {
        logPrintf("[JOY%d] centro anomalo (%u,%u): lascia la leva, riprovo\n", k + 1, cx, cy);
        return;
    }
    st.centerX    = cx;
    st.centerY    = cy;
    st.calibrated = true;
    jr.spanPosX = jr.spanNegX = jr.spanPosY = jr.spanNegY = JOY_INITIAL_SPAN;
    logPrintf("[JOY%d] centro calibrato: X=%u Y=%u\n", k + 1, cx, cy);
}

// Segna il joystick k come scollegato: i suoi assi tornano a zero.
void joyLost(int k) {
    JoyStatus& st = g_state.joy[k];
    st.ok         = false;
    st.calibrated = false;
    st.button     = false;
    st.x = st.y = st.magnitude = 0;
    st.dir                     = JoyDir::Center;
    g_jr[k].sx = g_jr[k].sy = 0;
}

// Prepara il canale ch secondo il suo tipo:
//  servo 180°/360° -> modalita' servo + impulso iniziale
//  non usato       -> ingresso digitale (nessun impulso: il servo eventualmente collegato e' libero)
bool configureChannel(int ch) {
    JointRuntime& j = g_joint[ch];
    if (kindOf(ch) == ServoKind::Unused) {
        j.sentPulse = 0;
        return g_servos.setChannelMode(ch, Unit8Servos::DIGITAL_INPUT);
    }
    j.pulse = computePulse(ch);
    if (g_servos.model() == Unit8Servos::MODEL_8SERVOS) {
        if (!g_servos.setChannelMode(ch, Unit8Servos::SERVO_CTL)) return false;
        delay(10);  // il firmware della unit ha bisogno di qualche ms per cambiare modalita'
        if (!g_servos.setPulse(ch, j.pulse)) return false;
    } else {
        // 8Servos2 / Chain: passando in modalita' servo la unit applica l'angolo che ha in memoria
        // (0 gradi all'accensione). Prima l'angolo giusto, poi la modalita': nessuno scatto a 0.
        if (!g_servos.setPulse(ch, j.pulse) || !g_servos.flush(true)) return false;
        if (!g_servos.setChannelMode(ch, Unit8Servos::SERVO_CTL)) return false;
        delay(10);
    }
    j.sentPulse = j.pulse;
    return true;
}

// Posizione di partenza di un canale (servo 180° in HOME, 360° fermo)
void resetJoint(int ch) {
    const ServoSettings& c = g_set.servo[ch];
    g_joint[ch].pos        = c.homeDeg;
    g_joint[ch].speed      = 0.f;
    g_joint[ch].pulse      = computePulse(ch);
}

// Attiva i canali uno alla volta: i servo 180° scattano alla loro posizione in
// momenti diversi, evitando un picco di corrente che fa calare la tensione.
bool initServos() {
    for (int i = 0; i < NUM_CH; ++i) {
        if (!configureChannel(i)) return false;
        if (kindOf(i) == ServoKind::Positional180) delay(SERVO_STAGGER_MS);
    }
    g_servoFailStreak = 0;
    return true;
}

bool anyMissing() {
    if (g_portAChain) return false;  // la scansione riguarda il bus I2C della Port A, qui non c'e'
    if (!g_state.servoOk) return true;
    if (g_set.imu.enabled && !g_state.imuOk) return true;
    if (g_virtualJoy.load()) return false;  // joystick a video: le leve fisiche possono mancare
    for (int k = 0; k < NUM_JOY; ++k) {
        if (!g_state.joy[k].ok) return true;
    }
    return false;
}

// Joystick a video: sostituisce gli assi letti dalla leva fisica k.
// Zona morta ed expo valgono come per le leve; inversioni e scambio assi no
// (servono a correggere il montaggio delle leve fisiche).
void applyVirtualStick(int k, uint32_t now) {
    JoyStatus&  st = g_state.joy[k];
    JoyRuntime& jr = g_jr[k];
    float       x = 0, y = 0;
    const uint32_t stamp = g_virtStamp[k].load();
    if (stamp != 0 && now - stamp <= VIRTUAL_JOY_TIMEOUT_MS) {
        const uint32_t p = g_virtPos[k].load();
        x                = clampf(((int)(p >> 16) - 1000) / 1000.f, -1.f, 1.f);
        y                = clampf(((int)(p & 0xFFFF) - 1000) / 1000.f, -1.f, 1.f);
    }
    float m = sqrtf(x * x + y * y);
    if (m > 1.f) {
        x /= m;
        y /= m;
        m = 1.f;
    }
    st.x         = x;
    st.y         = y;
    st.magnitude = m;
    st.angleDeg  = atan2f(y, x) * 180.f / PI;
    if (st.angleDeg < 0) st.angleDeg += 360.f;
    st.dir = (m < deadzone() || m < 0.02f) ? JoyDir::Center : dirFromAngle(st.angleDeg);
    jr.sx  = shapeAxis(x);
    jr.sy  = shapeAxis(y);
}

void tryConnect() {
    for (int k = 0; k < NUM_JOY && !g_portAChain; ++k) {  // Port A seriale: niente Joystick2 I2C
        JoyStatus&  st = g_state.joy[k];
        JoyRuntime& jr = g_jr[k];
        if (st.ok || !jr.dev.probe()) continue;
        st.ok         = true;
        st.calibrated = false;
        jr.failStreak = 0;
        jr.ledSent    = 0xFFFFFFFF;
        jr.btnPrev    = false;
        jr.longFired  = false;
        jr.dev.readFirmwareVersion(st.fw);
        logPrintf("[JOY%d] trovato a 0x%02X, firmware %u\n", k + 1, JOY_ADDR[k], st.fw);
    }
    if (!g_state.servoOk && g_servos.probe()) {
        g_servos.readFirmwareVersion(g_state.servoFw);
        if (initServos()) {
            g_state.servoOk = true;
            logPrintf(g_servos.isChain() ? "[SERVO] %s trovata in posizione %u, firmware %u\n"
                                         : "[SERVO] %s trovata a 0x%02X, firmware %u\n",
                      Unit8Servos::modelName(g_servos.model()), g_servos.address(), g_state.servoFw);
            if (g_servos.isChain()) {
                const bool sw = g_servos.chainSwapped();
                logPrintf("[CHAIN] seriale: RX=G%d TX=G%d%s\n", sw ? g_servos.chainTxPin() : g_servos.chainRxPin(),
                          sw ? g_servos.chainRxPin() : g_servos.chainTxPin(), sw ? " (fili invertiti)" : "");
            }
        }
    }
    for (int k = 0; k < NUM_JOY; ++k) {
        if (g_state.joy[k].ok && !g_state.joy[k].calibrated) calibrateCenter(k);
    }
    if (g_set.imu.enabled && !g_state.imuOk) {
        bool ok = false;
        if (g_set.imu.source == (uint8_t)ImuSource::Internal) {
            ok = M5.Imu.isEnabled();  // IMU della scheda (Core2: MPU6886), gia' avviata da M5.begin()
            if (ok) logPrintf("[IMU] uso l'IMU interna della scheda\n");
        } else if (!g_portAChain && g_imu.probe() && g_imu.init()) {  // IMU Unit: serve l'I2C della Port A
            ok = true;
            logPrintf("[IMU] MPU6886 trovata a 0x%02X\n", IMU_I2C_ADDR);
        }
        if (ok) {
            g_state.imuOk   = true;
            g_imuFailStreak = 0;
            g_imuFiltValid  = false;
            g_imuRezero     = true;
        }
    }

    // scansione diagnostica del bus: solo se manca qualcosa, al massimo ogni 5 s
    const uint32_t now = millis();
    if (anyMissing() && (g_lastScanMs == 0 || now - g_lastScanMs >= 5000)) {
        g_lastScanMs = now ? now : 1;
        scanBus();
    }
}

// Cambia l'indirizzo del joystick collegato da JOY1 (0x63, fabbrica) a JOY2 (0x64).
// Il comando cambia TUTTI i joystick a 0x63: va collegato solo quello da cambiare.
void setJoy2Address() {
    AddrResult r;
    if (g_portAChain) {
        r = AddrResult::NoJoystick;  // la Port A e' la seriale della Chain
    } else if (M5.Ex_I2C.scanID(JOY2_I2C_ADDR, I2C_FREQ_HZ)) {
        r = AddrResult::AlreadySet;
    } else if (!M5.Ex_I2C.scanID(JOY1_I2C_ADDR, I2C_FREQ_HZ)) {
        r = AddrResult::NoJoystick;
    } else {
        // Il firmware del joystick salva l'indirizzo nella sua flash e riavvia l'I2C:
        // l'esito della scrittura puo' non essere affidabile, conta solo se poi risponde.
        g_jr[0].dev.writeI2cAddress(JOY2_I2C_ADDR);
        r = AddrResult::WriteFailed;
        for (int t = 0; t < 20; ++t) {
            vTaskDelay(pdMS_TO_TICKS(25));
            if (M5.Ex_I2C.scanID(JOY2_I2C_ADDR, I2C_FREQ_HZ)) {
                r = AddrResult::Ok;
                break;
            }
        }
    }
    if (r == AddrResult::Ok) {
        joyLost(0);       // il joystick che era a 0x63 ora e' il joystick 2
        g_lastRetryMs = 0;  // lo ricollega subito
        g_lastScanMs  = 0;
    }
    g_state.addrResult = r;
    g_state.addrSeq++;
    logPrintf("[JOY] cambio indirizzo 0x%02X -> 0x%02X: esito %d\n", JOY1_I2C_ADDR, JOY2_I2C_ADDR, (int)r);
}

// Legge il joystick k: posizione, assi sagomati e pulsante.
// click del pulsante = modalita' successiva, pressione lunga = HOME
void readJoystick(int k, uint32_t now, uint32_t& cmds) {
    JoyStatus&  st = g_state.joy[k];
    JoyRuntime& jr = g_jr[k];
    jr.sx = jr.sy = 0;
    st.x = st.y = st.magnitude = 0;
    st.dir    = JoyDir::Center;
    st.button = false;
    if (!st.ok) return;

    uint16_t rx, ry;
    if (!jr.dev.readRaw(rx, ry)) {
        st.errors++;
        if (++jr.failStreak >= 5) {
            joyLost(k);  // i suoi servo si fermano finche' non torna
            logPrintf("[JOY%d] perso il collegamento\n", k + 1);
        }
        return;
    }
    jr.failStreak = 0;
    st.rawX       = rx;
    st.rawY       = ry;

    int32_t dx = (int32_t)rx - st.centerX;
    int32_t dy = (int32_t)st.centerY - ry;  // ADC piu' basso = leva in SU
    const JoySettings& js = g_set.joy[k];
    if (js.swapXY) {
        const int32_t t = dx;
        dx              = dy;
        dy              = t;
    }
    if (js.invertX) dx = -dx;
    if (js.invertY) dy = -dy;

    float x = normAxis(dx, jr.spanPosX, jr.spanNegX);
    float y = normAxis(dy, jr.spanPosY, jr.spanNegY);
    float m = sqrtf(x * x + y * y);
    if (m > 1.f) {
        x /= m;
        y /= m;
        m = 1.f;
    }
    st.x         = x;
    st.y         = y;
    st.magnitude = m;
    st.angleDeg  = atan2f(y, x) * 180.f / PI;
    if (st.angleDeg < 0) st.angleDeg += 360.f;
    st.dir = (m < deadzone() || m < 0.02f) ? JoyDir::Center : dirFromAngle(st.angleDeg);
    if (st.calibrated) {  // senza centro valido la leva non comanda nulla
        jr.sx = shapeAxis(x);
        jr.sy = shapeAxis(y);
    }

    // pulsante (letto a parte: un errore sul pulsante non scarta gli assi)
    bool btn;
    if (!jr.dev.readButton(btn)) {
        st.button = jr.btnPrev;  // stato precedente, nessun evento
        st.errors++;
        return;
    }
    st.button = btn;
    if (btn && !jr.btnPrev) {
        jr.btnDownMs = now;
        jr.longFired = false;
    }
    if (btn && !jr.longFired && now - jr.btnDownMs >= JOY_LONGPRESS_MS) {
        jr.longFired = true;
        cmds |= CMD_HOME;
    }
    if (!btn && jr.btnPrev && !jr.longFired) cmds |= CMD_NEXT_MODE;
    jr.btnPrev = btn;
}

// Applica le impostazioni cambiate dal menu (eseguito dal task di controllo).
void applySettings() {
    const uint32_t rev = Settings::revision();
    if (rev == g_setRev) return;
    g_setRev = rev;
    SettingsData nd;
    Settings::get(nd);

    bool kindChanged[NUM_CH];
    for (int i = 0; i < NUM_CH; ++i) kindChanged[i] = nd.servo[i].kind != g_set.servo[i].kind;
    if (nd.imu.enabled != g_set.imu.enabled || nd.imu.source != g_set.imu.source) {
        g_state.imuOk = false;  // (ri)collegamento al prossimo tentativo
        g_lastRetryMs = 0;
    }
    const bool controllerChanged = nd.servoModel != g_set.servoModel || nd.servoAddr != g_set.servoAddr;
    // la Port A cambia uso (I2C <-> seriale Chain): si applica solo con un riavvio
    const bool portARoleChanged = (nd.servoModel == CTRL_CHAIN_PORT_A) != g_portAChain;
    g_state.restartNeeded       = portARoleChanged;
    g_set = nd;
    if (controllerChanged && portARoleChanged) {
        logPrintf("[CFG] il controller scelto cambia l'uso della Port A: verra' applicato al riavvio\n");
    } else if (controllerChanged) {
        // altro modello o indirizzo: la unit va cercata e inizializzata da capo
        g_servos.setChainPins(g_servos.chainRxPin(), g_servos.chainTxPin());  // (riparte la seriale)
        g_servos.setTarget(driverModel(g_set.servoModel), g_set.servoAddr);
        g_state.servoOk = false;
        g_lastRetryMs   = 0;
        g_lastScanMs    = 0;
        for (int i = 0; i < NUM_CH; ++i) {
            g_joint[i].sentPulse = 0;
            g_joint[i].pulse     = computePulse(i);
        }
        logPrintf("[CFG] controller servo: %s, %s %u\n", Unit8Servos::modelName(g_servos.model()),
                  g_servos.isChain() ? "posizione" : "indirizzo", g_set.servoAddr);
    }

    for (int i = 0; i < NUM_CH; ++i) {
        JointRuntime&        j = g_joint[i];
        const ServoSettings& c = g_set.servo[i];
        if (kindChanged[i]) {
            resetJoint(i);
            if (g_state.servoOk && !configureChannel(i)) {
                g_state.servoErrors++;
                g_state.servoOk = false;  // reinizializza tutti i canali alla riconnessione
            }
            logPrintf("[CFG] CH%d: nuovo tipo %u\n", i, c.kind);
        }
        // (se i nuovi limiti escludono la posizione attuale, il servo ci rientra lentamente
        //  nel ciclo di controllo: niente scatti)
    }
    g_imuRezero = true;  // assegnazione o sensibilita' dell'IMU possono essere cambiate
}

// Legge l'IMU e calcola l'inclinazione filtrata.
void readImu() {
    if (!g_set.imu.enabled || !g_state.imuOk) return;
    float ax, ay, az;
    const bool readOk = g_set.imu.source == (uint8_t)ImuSource::Internal ? M5.Imu.getAccel(&ax, &ay, &az)
                                                                         : g_imu.readAccel(ax, ay, az);
    if (!readOk || (ax == 0 && ay == 0 && az == 0)) {
        g_state.imuErrors++;
        if (++g_imuFailStreak >= 5) {
            g_state.imuOk = false;  // i servo dell'IMU restano fermi finche' non torna
            logPrintf("[IMU] perso il collegamento\n");
        }
        return;
    }
    g_imuFailStreak = 0;
    const float pitch = atan2f(-ax, sqrtf(ay * ay + az * az)) * 180.f / PI;
    const float roll  = atan2f(ay, az) * 180.f / PI;
    const float alpha = 1.f / g_set.imu.filter;  // 1 = nessun filtro
    if (!g_imuFiltValid) {
        g_state.imuPitch = pitch;
        g_state.imuRoll  = roll;
        g_imuFiltValid   = true;
    } else {
        // differenze riportate in +-180: niente salti quando l'angolo passa da +179 a -179
        g_state.imuPitch = wrap180(g_state.imuPitch + wrap180(pitch - g_state.imuPitch) * alpha);
        g_state.imuRoll  = wrap180(g_state.imuRoll + wrap180(roll - g_state.imuRoll) * alpha);
    }
}

void publish() {
    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        g_shared = g_state;
        xSemaphoreGive(g_mutex);
    }
}

// ----------------------------------------------------------------------------
//  Un passo del ciclo di controllo
// ----------------------------------------------------------------------------
void controlStep(float dt, uint32_t now) {
    uint32_t cmds = g_cmds.exchange(0);
    g_state.loopCount++;

    applySettings();
    const bool menu = g_menuActive.load();
    const bool virt = g_virtualJoy.load();
    g_state.menuActive = menu;
    g_state.virtualJoy = virt;

    // --- riconnessione automatica ---
    // (anche per ritentare la calibrazione del centro se non e' ancora riuscita)
    bool needRetry = !g_state.servoOk || (g_set.imu.enabled && !g_state.imuOk);
    if (!virt && !g_portAChain) {  // con i joystick a video (o la Port A seriale) le leve fisiche non servono
        for (int k = 0; k < NUM_JOY; ++k) needRetry |= !g_state.joy[k].ok || !g_state.joy[k].calibrated;
    }
    if (needRetry && (g_lastRetryMs == 0 || now - g_lastRetryMs >= 1000)) {
        g_lastRetryMs = now ? now : 1;
        tryConnect();
    }

    if (cmds & CMD_SET_ADDR) setJoy2Address();
    if (cmds & CMD_IMU_ZERO) g_imuRezero = true;
    for (int k = 0; k < NUM_JOY; ++k) {
        if ((cmds & (CMD_RECAL0 << k)) && g_state.joy[k].ok) calibrateCenter(k);
    }

    // --- lettura joystick e IMU ---
    // (con il menu aperto i pulsanti dei joystick non cambiano modalita' e non fanno HOME)
    uint32_t joyCmds = 0;
    for (int k = 0; k < NUM_JOY; ++k) readJoystick(k, now, joyCmds);
    if (virt) {
        for (int k = 0; k < NUM_JOY; ++k) applyVirtualStick(k, now);
    }
    if (!menu) cmds |= joyCmds;
    readImu();

    // --- comandi ---
    if (cmds & CMD_NEXT_MODE) g_state.mode = (g_state.mode + 1) % NUM_MODES;
    if (cmds & CMD_PAUSE) {
        g_state.paused = !g_state.paused;
        if (g_state.paused) g_state.homing = false;
    }
    if (cmds & CMD_HOME) {
        g_state.homing = true;
        g_state.paused = false;
    }
    const bool inputOn = !g_state.paused && !menu;  // leve e IMU comandano i servo
    // muovere decisamente una leva interrompe il ritorno a HOME
    if (g_state.homing && !(cmds & CMD_HOME) && inputOn) {
        for (int k = 0; k < NUM_JOY; ++k) {
            if (fabsf(g_jr[k].sx) > 0.5f || fabsf(g_jr[k].sy) > 0.5f) g_state.homing = false;
        }
    }

    // --- ingresso di ogni canale dagli assi dei joystick (modalita' attiva) ---
    const ModeConfig& mode = MODES[g_state.mode];
    float             input[NUM_CH] = {};
    if (inputOn) {
        for (int k = 0; k < NUM_JOY; ++k) {
            // (assi a zero se il joystick manca o non e' calibrato)
            const int8_t xs = g_set.axis[g_state.mode][k][0], ys = g_set.axis[g_state.mode][k][1];
            if (xs >= 0 && xs < NUM_CH) input[xs] = g_jr[k].sx;
            if (ys >= 0 && ys < NUM_CH) input[ys] = g_jr[k].sy;
        }
    }

    // --- IMU: i servo assegnati seguono l'inclinazione ---
    const int  previewCh = g_previewCh.load();
    const int  pitchCh   = g_set.imu.pitchCh, rollCh = g_set.imu.rollCh;
    const bool imuActive = g_set.imu.enabled && g_state.imuOk && g_imuFiltValid && inputOn &&
                           !g_state.homing && previewCh < 0;
    g_state.imuActive = imuActive;
    float imuTarget[NUM_CH];
    for (int i = 0; i < NUM_CH; ++i) imuTarget[i] = g_joint[i].pos;
    if (imuActive) {
        // quando l'IMU inizia a comandare (o con AZZERA) la posizione attuale diventa lo zero:
        // nessuno scatto, i servo partono da dove si trovano
        if (!g_imuWasActive || g_imuRezero) {
            g_imuRefPitch     = g_state.imuPitch;
            g_imuRefRoll      = g_state.imuRoll;
            g_imuBasePitchPos = pitchCh >= 0 ? g_joint[pitchCh].pos : 90.f;
            g_imuBaseRollPos  = rollCh >= 0 ? g_joint[rollCh].pos : 90.f;
            g_imuRezero       = false;
        }
        const float sens = g_set.imu.sensX10 / 10.f;
        if (pitchCh >= 0) {
            const float sg = (g_set.imu.invertPitch ? -1.f : 1.f) * (g_set.servo[pitchCh].invert ? -1.f : 1.f);
            imuTarget[pitchCh] = g_imuBasePitchPos + sg * sens * wrap180(g_state.imuPitch - g_imuRefPitch);
        }
        if (rollCh >= 0) {
            const float sg = (g_set.imu.invertRoll ? -1.f : 1.f) * (g_set.servo[rollCh].invert ? -1.f : 1.f);
            imuTarget[rollCh] = g_imuBaseRollPos + sg * sens * wrap180(g_state.imuRoll - g_imuRefRoll);
        }
    }
    g_imuWasActive = imuActive;

    // --- aggiornamento giunti ---
    bool allHome = true;
    for (int i = 0; i < NUM_CH; ++i) {
        const ServoSettings& c  = g_set.servo[i];
        JointRuntime&        j  = g_joint[i];
        const float          in = input[i];
        const ServoKind      kd = kindOf(i);
        if (kd == ServoKind::Unused) {
            g_state.servo[i] = ServoStatus{0.f, 0};
            continue;
        }
        if (kd == ServoKind::Positional180) {
            const bool  imuDriven = imuActive && (i == pitchCh || i == rollCh);
            const float lo = c.minDeg, hi = c.maxDeg;
            const float cmd = c.invert ? -in : in;  // verso invertito
            if (j.pos < lo - 0.01f || j.pos > hi + 0.01f) {
                // fuori dai limiti (appena cambiati dal menu): rientra lentamente
                j.pos = approach(j.pos, clampf(j.pos, lo, hi), PREVIEW_SPEED_DEG_S * dt);
            } else if (i == previewCh) {
                // anteprima dal menu: va lentamente al valore che si sta regolando
                j.pos = approach(j.pos, (float)g_previewDeg.load(), PREVIEW_SPEED_DEG_S * dt);
            } else if (g_state.homing) {
                j.pos = approach(j.pos, c.homeDeg, g_set.homeSpeedDegS * dt);
                if (fabsf(c.homeDeg - j.pos) > 0.05f) allHome = false;
            } else if (imuDriven) {
                j.pos = approach(j.pos, clampf(imuTarget[i], c.minDeg, c.maxDeg), c.speedDegS * dt);
            } else if (inputOn && cmd != 0.f) {
                j.pos += cmd * c.speedDegS * dt;
            } else if (inputOn && c.autoHome) {
                j.pos = approach(j.pos, c.homeDeg, c.speedDegS * dt);  // leva rilasciata: torna in HOME
            }
            if (j.pos >= lo - 0.01f && j.pos <= hi + 0.01f) j.pos = clampf(j.pos, lo, hi);
            g_state.servo[i].value = j.pos;
        } else {
            j.speed                = (g_state.homing || i == previewCh) ? 0.f : in;
            g_state.servo[i].value = j.speed;
        }
        j.pulse                = computePulse(i);
        g_state.servo[i].pulse = j.pulse;
    }
    if (g_state.homing && allHome) g_state.homing = false;

    // --- invio impulsi alla Unit 8Servos (solo se cambiati, + refresh periodico) ---
    const bool refresh = now - g_lastRefreshMs >= SERVO_REFRESH_MS;
    if (refresh) g_lastRefreshMs = now;
    if (g_state.servoOk) {
        bool fail = false;
        for (int i = 0; i < NUM_CH; ++i) {
            if (kindOf(i) == ServoKind::Unused) continue;
            JointRuntime& j = g_joint[i];
            if (refresh || j.pulse != j.sentPulse) {
                if (g_servos.setPulse(i, j.pulse)) j.sentPulse = j.pulse;
                else fail = true;
            }
        }
        if (!g_servos.flush()) fail = true;  // Chain: un solo pacchetto con tutti gli angoli
        if (fail) {
            g_state.servoErrors++;
            if (++g_servoFailStreak >= 5) {
                g_state.servoOk = false;  // verra' reinizializzata alla riconnessione
                logPrintf("[SERVO] perso il collegamento\n");
            }
        } else {
            g_servoFailStreak = 0;
        }

        if (now - g_lastCurrentMs >= 200) {
            g_lastCurrentMs = now;
            float a;
            if (g_servos.readCurrent(a) && isfinite(a)) {
                g_state.currentA     = a;
                g_state.currentValid = true;
            }
        }
    } else {
        g_state.currentValid = false;
    }

    // --- LED dei joystick: colore della modalita' (rosso in pausa) ---
    const uint32_t ledWant = scaleColor(g_state.paused ? LED_COLOR_PAUSE : mode.ledColor, LED_BRIGHTNESS);
    for (int k = 0; k < NUM_JOY; ++k) {
        JoyRuntime& jr = g_jr[k];
        if (g_state.joy[k].ok && ledWant != jr.ledSent && jr.dev.setLed(ledWant)) jr.ledSent = ledWant;
    }

    // --- debug seriale ---
    if (DEBUG_SERIAL && now - g_lastDebugMs >= 250) {
        g_lastDebugMs = now;
        // una sola riga, scritta tutta insieme (o scartata se il PC non sta leggendo)
        char line[240];
        int  n = snprintf(line, sizeof(line), "srv=%d mode=%d%s%s", g_state.servoOk, g_state.mode + 1,
                          g_state.paused ? " PAUSA" : "", g_state.homing ? " HOME" : "");
        for (int k = 0; k < NUM_JOY && n > 0 && n < (int)sizeof(line); ++k) {
            const JoyStatus& st = g_state.joy[k];
            n += snprintf(line + n, sizeof(line) - n, " | j%d=%d%s xy=%+.2f,%+.2f btn=%d", k + 1, st.ok,
                          st.ok && !st.calibrated ? "(nocal)" : "", st.x, st.y, st.button);
        }
        if (n > 0 && n < (int)sizeof(line)) n += snprintf(line + n, sizeof(line) - n, " |");
        for (int i = 0; i < NUM_CH && n > 0 && n < (int)sizeof(line); ++i) {
            if (kindOf(i) == ServoKind::Unused) continue;
            n += snprintf(line + n, sizeof(line) - n, " ch%d=%u", i, g_joint[i].pulse);
        }
        if (g_set.imu.enabled && n > 0 && n < (int)sizeof(line)) {
            n += snprintf(line + n, sizeof(line) - n, " imu=%d%s p=%+.0f r=%+.0f", g_state.imuOk,
                          g_state.imuActive ? "*" : "", g_state.imuPitch, g_state.imuRoll);
        }
        if (g_state.currentValid && n > 0 && n < (int)sizeof(line)) {
            snprintf(line + n, sizeof(line) - n, " I=%.2fA", g_state.currentA);
        }
        // #cicli e tempo dall'avvio: se il controllo non si ferma mai, cicli ~= ms / 20
        logPrintf("%s #%lu t=%lums\n", line, (unsigned long)g_state.loopCount, (unsigned long)now);
    }
}

void controlTask(void*) {
    uint32_t prevUs = micros();
    for (;;) {
        const uint32_t startUs = micros();
        float          dt      = (startUs - prevUs) * 1e-6f;
        prevUs                 = startUs;
        if (dt > 0.1f) dt = 0.1f;
        controlStep(dt, millis());
        publish();

        // Attende SEMPRE almeno 1 ms, anche se il passo e' durato piu' del previsto:
        // cosi' il task di sistema IDLE gira sempre e il watchdog non riavvia la CoreS3.
        // (Niente "recupero" dei cicli persi: dopo un ritardo si riparte normalmente.)
        const uint32_t elapsedMs = (micros() - startUs) / 1000;
        const uint32_t waitMs    = (elapsedMs + 1 >= CONTROL_PERIOD_MS) ? 1 : CONTROL_PERIOD_MS - elapsedMs;
        vTaskDelay(pdMS_TO_TICKS(waitMs));
    }
}

}  // namespace

// ============================================================================
//  API pubblica
// ============================================================================
namespace Arm {

void begin() {
    g_mutex = xSemaphoreCreateMutex();

    g_setRev = Settings::revision();
    Settings::get(g_set);

    // Port A (rossa). I pin dipendono dalla scheda (CoreS3: G2/G1, Core2: G32/G33).
    int sda = M5.getPin(m5::pin_name_t::port_a_sda);
    int scl = M5.getPin(m5::pin_name_t::port_a_scl);
    if (sda < 0 || scl < 0) {
        sda = PORTA_SDA_PIN;
        scl = PORTA_SCL_PIN;
    }
    // Uso della Port A, deciso una volta all'avvio:
    //  - normalmente bus I2C esterno (Joystick2, 8Servos/8Servos2, IMU Unit)
    //  - con "8Servos2 Chain su Port A" seriale UART della catena (per la Core2, che ha solo la Port A)
    g_portAChain       = g_set.servoModel == CTRL_CHAIN_PORT_A;
    g_state.portAChain = g_portAChain;
    int crx, ctx;
    if (g_portAChain) {
        crx = sda;  // filo giallo (se il verso e' sbagliato il driver scambia RX e TX da solo)
        ctx = scl;  // filo bianco
        logPrintf("[CHAIN] Port A usata come seriale: RX=G%d TX=G%d (niente I2C sulla Port A)\n", crx, ctx);
    } else {
        M5.Ex_I2C.begin(I2C_NUM_0, sda, scl);
        logPrintf("[I2C] Port A: SDA=G%d SCL=G%d\n", sda, scl);
        // Port C (UART) per la Unit 8Servos2 Chain (CoreS3: G18/G17, Core2: G13/G14)
        crx = M5.getPin(m5::pin_name_t::port_c_rxd);
        ctx = M5.getPin(m5::pin_name_t::port_c_txd);
        if (crx < 0 || ctx < 0) {
            crx = CHAIN_RX_PIN;
            ctx = CHAIN_TX_PIN;
        }
        if (ctrlIsChain(g_set.servoModel)) logPrintf("[CHAIN] Port C: RX=G%d TX=G%d\n", crx, ctx);
    }

    for (int k = 0; k < NUM_JOY; ++k) g_jr[k].dev.begin(&M5.Ex_I2C, JOY_ADDR[k], I2C_FREQ_HZ);
    g_servos.setChainPins(crx, ctx);
    g_servos.begin(&M5.Ex_I2C, g_set.servoAddr, I2C_FREQ_HZ, driverModel(g_set.servoModel));
    g_imu.begin(&M5.Ex_I2C, IMU_I2C_ADDR, I2C_FREQ_HZ);

    for (int i = 0; i < NUM_CH; ++i) {
        resetJoint(i);
        const bool pos180       = kindOf(i) == ServoKind::Positional180;
        g_state.servo[i].value = pos180 ? g_joint[i].pos : 0.f;
        g_state.servo[i].pulse = kindOf(i) == ServoKind::Unused ? 0 : g_joint[i].pulse;
    }

    tryConnect();
    g_lastRetryMs = millis();
    publish();

    // Task di controllo sul core 0 (loop() e display restano sul core 1)
    xTaskCreatePinnedToCore(controlTask, "arm", 6144, nullptr, 3, nullptr, 0);
}

void getSnapshot(ArmSnapshot& out) {
    if (xSemaphoreTake(g_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        out = g_shared;
        xSemaphoreGive(g_mutex);
    }
}

void requestNextMode() { g_cmds.fetch_or(CMD_NEXT_MODE); }
void requestHome() { g_cmds.fetch_or(CMD_HOME); }
void requestTogglePause() { g_cmds.fetch_or(CMD_PAUSE); }
void requestRecalibrate(int joy) {
    if (joy >= 0 && joy < NUM_JOY) g_cmds.fetch_or(CMD_RECAL0 << joy);
}
void requestSetJoy2Address() { g_cmds.fetch_or(CMD_SET_ADDR); }
void requestImuZero() { g_cmds.fetch_or(CMD_IMU_ZERO); }
void setMenuActive(bool active) { g_menuActive.store(active); }
bool portAIsChain() { return g_portAChain; }
void setVirtualJoy(bool active) {
    for (int k = 0; k < NUM_JOY; ++k) {  // si parte con gli stick al centro
        g_virtStamp[k].store(0);
        g_virtPos[k].store(1000u << 16 | 1000u);
    }
    g_virtualJoy.store(active);
}
void setVirtualStick(int joy, float x, float y) {
    if (joy < 0 || joy >= NUM_JOY) return;
    const uint32_t px = (uint32_t)lroundf(clampf(x, -1.f, 1.f) * 1000.f + 1000.f);
    const uint32_t py = (uint32_t)lroundf(clampf(y, -1.f, 1.f) * 1000.f + 1000.f);
    g_virtPos[joy].store(px << 16 | py);
    const uint32_t now = millis();
    g_virtStamp[joy].store(now ? now : 1);
}
void setPreview(int ch, int deg) {
    g_previewDeg.store(deg);
    g_previewCh.store(ch >= 0 && ch < NUM_CH ? ch : -1);
}

const char* dirName(JoyDir d) {
    switch (d) {
        case JoyDir::N:  return "SU";
        case JoyDir::NE: return "SU-DESTRA";
        case JoyDir::E:  return "DESTRA";
        case JoyDir::SE: return "GIU-DESTRA";
        case JoyDir::S:  return "GIU";
        case JoyDir::SW: return "GIU-SINISTRA";
        case JoyDir::W:  return "SINISTRA";
        case JoyDir::NW: return "SU-SINISTRA";
        default:         return "CENTRO";
    }
}

}  // namespace Arm
