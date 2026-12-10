#include "arm.h"

#include <Arduino.h>
#include <M5Unified.h>
#include <math.h>

#include <algorithm>
#include <atomic>

#include "joystick2.h"
#include "serial_log.h"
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
    CMD_RECAL0    = 1u << 4,  // + indice del joystick
};

std::atomic<uint32_t> g_cmds{0};
SemaphoreHandle_t     g_mutex = nullptr;
ArmSnapshot           g_shared;  // copia pubblicata per la UI (protetta da g_mutex)
ArmSnapshot           g_state;   // stato di lavoro del task di controllo

Unit8Servos g_servos;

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
JointRuntime g_joint[NUM_SERVOS];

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

// Zona morta + curva "expo" per avere precisione vicino al centro.
float shapeAxis(float v) {
    float a = fabsf(v);
    if (a < JOY_DEADZONE) return 0.f;
    a = (a - JOY_DEADZONE) / (1.f - JOY_DEADZONE);
    a = (1.f - JOY_EXPO) * a + JOY_EXPO * a * a * a;
    return copysignf(a, v);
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
    const ServoConfig&  c = SERVOS[i];
    const JointRuntime& j = g_joint[i];
    float us;
    if (c.kind == ServoKind::Positional180) {
        const float deg = c.invert ? 180.f - j.pos : j.pos;
        us              = c.pulseMinUs + (float)(c.pulseMaxUs - c.pulseMinUs) * deg / 180.f;
    } else {
        const float s = c.invert ? -j.speed : j.speed;
        us            = c.stopUs + s * c.spanUs;
    }
    return (uint16_t)lroundf(clampf(us, 400.f, 2600.f));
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

// Attiva i canali uno alla volta: i servo 180° scattano alla loro posizione in
// momenti diversi, evitando un picco di corrente che fa calare la tensione.
bool initServos() {
    for (int i = 0; i < NUM_SERVOS; ++i) {
        g_joint[i].pulse = computePulse(i);
        if (!g_servos.setChannelMode(SERVOS[i].channel, Unit8Servos::SERVO_CTL)) return false;
        delay(10);  // il firmware della unit ha bisogno di qualche ms per cambiare modalita'
        if (!g_servos.setPulse(SERVOS[i].channel, g_joint[i].pulse)) return false;
        g_joint[i].sentPulse = g_joint[i].pulse;
        if (SERVOS[i].kind == ServoKind::Positional180) delay(SERVO_STAGGER_MS);
    }
    g_servoFailStreak = 0;
    return true;
}

bool anyMissing() {
    if (!g_state.servoOk) return true;
    for (int k = 0; k < NUM_JOY; ++k) {
        if (!g_state.joy[k].ok) return true;
    }
    return false;
}

void tryConnect() {
    for (int k = 0; k < NUM_JOY; ++k) {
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
            logPrintf("[SERVO] trovato a 0x%02X, firmware %u\n", SERVO8_I2C_ADDR, g_state.servoFw);
        }
    }
    for (int k = 0; k < NUM_JOY; ++k) {
        if (g_state.joy[k].ok && !g_state.joy[k].calibrated) calibrateCenter(k);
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
    if (M5.Ex_I2C.scanID(JOY2_I2C_ADDR, I2C_FREQ_HZ)) {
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
    if (JOY_SWAP_XY[k]) {
        const int32_t t = dx;
        dx              = dy;
        dy              = t;
    }
    if (JOY_INVERT_X[k]) dx = -dx;
    if (JOY_INVERT_Y[k]) dy = -dy;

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
    st.dir = (m < JOY_DEADZONE) ? JoyDir::Center : dirFromAngle(st.angleDeg);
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

    // --- riconnessione automatica ---
    // (anche per ritentare la calibrazione del centro se non e' ancora riuscita)
    bool needRetry = !g_state.servoOk;
    for (int k = 0; k < NUM_JOY; ++k) needRetry |= !g_state.joy[k].ok || !g_state.joy[k].calibrated;
    if (needRetry && (g_lastRetryMs == 0 || now - g_lastRetryMs >= 1000)) {
        g_lastRetryMs = now ? now : 1;
        tryConnect();
    }

    if (cmds & CMD_SET_ADDR) setJoy2Address();
    for (int k = 0; k < NUM_JOY; ++k) {
        if ((cmds & (CMD_RECAL0 << k)) && g_state.joy[k].ok) calibrateCenter(k);
    }

    // --- lettura joystick ---
    for (int k = 0; k < NUM_JOY; ++k) readJoystick(k, now, cmds);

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
    // muovere decisamente una leva interrompe il ritorno a HOME
    if (g_state.homing && !(cmds & CMD_HOME)) {
        for (int k = 0; k < NUM_JOY; ++k) {
            if (fabsf(g_jr[k].sx) > 0.5f || fabsf(g_jr[k].sy) > 0.5f) g_state.homing = false;
        }
    }

    // --- ingresso di ogni servo dagli assi dei joystick (modalita' attiva) ---
    const ModeConfig& mode = MODES[g_state.mode];
    float             input[NUM_SERVOS] = {};
    if (!g_state.paused) {
        for (int k = 0; k < NUM_JOY; ++k) {
            // (assi a zero se il joystick manca o non e' calibrato)
            const int8_t xs = mode.axis[k][0], ys = mode.axis[k][1];
            if (xs >= 0) input[xs] = g_jr[k].sx;
            if (ys >= 0) input[ys] = g_jr[k].sy;
        }
    }

    // --- aggiornamento giunti ---
    bool allHome = true;
    for (int i = 0; i < NUM_SERVOS; ++i) {
        const ServoConfig& c  = SERVOS[i];
        JointRuntime&      j  = g_joint[i];
        const float        in = input[i];
        if (c.kind == ServoKind::Positional180) {
            if (g_state.homing) {
                const float step = HOME_SPEED_DEG_S * dt;
                const float err  = c.homeDeg - j.pos;
                j.pos += clampf(err, -step, step);
                if (fabsf(c.homeDeg - j.pos) > 0.05f) allHome = false;
            } else {
                j.pos += in * c.maxSpeedDegS * dt;
            }
            j.pos = clampf(j.pos, c.minDeg, c.maxDeg);
            g_state.servo[i].value = j.pos;
        } else {
            j.speed                = g_state.homing ? 0.f : in;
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
        for (int i = 0; i < NUM_SERVOS; ++i) {
            JointRuntime& j = g_joint[i];
            if (refresh || j.pulse != j.sentPulse) {
                if (g_servos.setPulse(SERVOS[i].channel, j.pulse)) j.sentPulse = j.pulse;
                else fail = true;
            }
        }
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
        char line[224];
        int  n = snprintf(line, sizeof(line), "srv=%d mode=%d%s%s", g_state.servoOk, g_state.mode + 1,
                          g_state.paused ? " PAUSA" : "", g_state.homing ? " HOME" : "");
        for (int k = 0; k < NUM_JOY && n > 0 && n < (int)sizeof(line); ++k) {
            const JoyStatus& st = g_state.joy[k];
            n += snprintf(line + n, sizeof(line) - n, " | j%d=%d%s xy=%+.2f,%+.2f btn=%d", k + 1, st.ok,
                          st.ok && !st.calibrated ? "(nocal)" : "", st.x, st.y, st.button);
        }
        if (n > 0 && n < (int)sizeof(line)) n += snprintf(line + n, sizeof(line) - n, " |");
        for (int i = 0; i < NUM_SERVOS && n > 0 && n < (int)sizeof(line); ++i) {
            n += snprintf(line + n, sizeof(line) - n, " ch%u=%u", SERVOS[i].channel, g_joint[i].pulse);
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

    // Port A della CoreS3: bus I2C esterno gestito da M5Unified (separato dal bus interno)
    M5.Ex_I2C.begin(I2C_NUM_0, PORTA_SDA_PIN, PORTA_SCL_PIN);

    for (int k = 0; k < NUM_JOY; ++k) g_jr[k].dev.begin(&M5.Ex_I2C, JOY_ADDR[k], I2C_FREQ_HZ);
    g_servos.begin(&M5.Ex_I2C, SERVO8_I2C_ADDR, I2C_FREQ_HZ);

    for (int i = 0; i < NUM_SERVOS; ++i) {
        g_joint[i].pos   = SERVOS[i].kind == ServoKind::Positional180 ? SERVOS[i].homeDeg : 0.f;
        g_joint[i].speed = 0.f;
        g_joint[i].pulse = computePulse(i);
        g_state.servo[i].value = SERVOS[i].kind == ServoKind::Positional180 ? g_joint[i].pos : 0.f;
        g_state.servo[i].pulse = g_joint[i].pulse;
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
