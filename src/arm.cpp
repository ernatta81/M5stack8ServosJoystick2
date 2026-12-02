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
    CMD_RECAL     = 1u << 3,
};

std::atomic<uint32_t> g_cmds{0};
SemaphoreHandle_t     g_mutex = nullptr;
ArmSnapshot           g_shared;  // copia pubblicata per la UI (protetta da g_mutex)
ArmSnapshot           g_state;   // stato di lavoro del task di controllo

Joystick2   g_joy;
Unit8Servos g_servos;

struct JointRuntime {
    float    pos       = 90;  // gradi (servo 180°)
    float    speed     = 0;   // -1..+1 (servo 360°)
    uint16_t pulse     = 1500;
    uint16_t sentPulse = 0;   // 0 = mai inviato
};
JointRuntime g_joint[NUM_SERVOS];

// escursione del joystick per lato (auto-adattiva)
float g_spanPosX = JOY_INITIAL_SPAN, g_spanNegX = JOY_INITIAL_SPAN;
float g_spanPosY = JOY_INITIAL_SPAN, g_spanNegY = JOY_INITIAL_SPAN;

bool     g_btnPrev   = false;
uint32_t g_btnDownMs = 0;
bool     g_longFired = false;

uint8_t  g_joyFailStreak   = 0;
uint8_t  g_servoFailStreak = 0;
uint32_t g_lastRetryMs     = 0;
uint32_t g_lastRefreshMs   = 0;
uint32_t g_lastCurrentMs   = 0;
uint32_t g_lastDebugMs     = 0;
uint32_t g_lastScanMs      = 0;
bool     g_scanPrinted     = false;
uint32_t g_ledSent         = 0xFFFFFFFF;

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

// Legge il centro del joystick (la leva NON deve essere toccata).
void calibrateCenter() {
    uint32_t sx = 0, sy = 0;
    int      n  = 0;
    for (int k = 0; k < 16; ++k) {
        uint16_t x, y;
        if (g_joy.readRaw(x, y)) {
            sx += x;
            sy += y;
            ++n;
        }
        delay(10);
    }
    // Finche' la calibrazione non riesce il joystick viene IGNORATO (nessun movimento non comandato).
    g_state.calibrated = false;
    if (n < 8) {
        logPrintf("[JOY] calibrazione fallita (lettura I2C), riprovo\n");
        return;
    }
    const uint16_t cx = sx / n, cy = sy / n;
    // Se il valore e' troppo lontano dal centro teorico, la leva era probabilmente spostata.
    if (abs((int)cx - 32768) > 16000 || abs((int)cy - 32768) > 16000) {
        logPrintf("[JOY] centro anomalo (%u,%u): lascia la leva, riprovo\n", cx, cy);
        return;
    }
    g_state.centerX    = cx;
    g_state.centerY    = cy;
    g_state.calibrated = true;
    g_spanPosX = g_spanNegX = g_spanPosY = g_spanNegY = JOY_INITIAL_SPAN;
    logPrintf("[JOY] centro calibrato: X=%u Y=%u\n", cx, cy);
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

void tryConnect() {
    if (!g_state.joyOk && g_joy.probe()) {
        g_state.joyOk  = true;
        g_joyFailStreak = 0;
        g_ledSent       = 0xFFFFFFFF;
        g_btnPrev       = false;
        g_joy.readFirmwareVersion(g_state.joyFw);
        logPrintf("[JOY] trovato a 0x%02X, firmware %u\n", JOY2_I2C_ADDR, g_state.joyFw);
    }
    if (!g_state.servoOk && g_servos.probe()) {
        g_servos.readFirmwareVersion(g_state.servoFw);
        if (initServos()) {
            g_state.servoOk = true;
            logPrintf("[SERVO] trovato a 0x%02X, firmware %u\n", SERVO8_I2C_ADDR, g_state.servoFw);
        }
    }
    if (g_state.joyOk && !g_state.calibrated) calibrateCenter();

    // scansione diagnostica del bus: solo se manca qualcosa, al massimo ogni 5 s
    const uint32_t now = millis();
    if ((!g_state.joyOk || !g_state.servoOk) && (g_lastScanMs == 0 || now - g_lastScanMs >= 5000)) {
        g_lastScanMs = now ? now : 1;
        scanBus();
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

    // --- riconnessione automatica ---
    // (anche per ritentare la calibrazione del centro se non e' ancora riuscita)
    const bool needRetry = !g_state.joyOk || !g_state.servoOk || !g_state.calibrated;
    if (needRetry && now - g_lastRetryMs >= 1000) {
        g_lastRetryMs = now;
        tryConnect();
    }

    if ((cmds & CMD_RECAL) && g_state.joyOk) calibrateCenter();

    // --- lettura joystick ---
    float sx = 0, sy = 0;  // valori "sagomati" usati per muovere i servo
    g_state.x = g_state.y = g_state.magnitude = 0;
    g_state.dir    = JoyDir::Center;
    g_state.button = false;

    if (g_state.joyOk) {
        uint16_t rx, ry;
        if (g_joy.readRaw(rx, ry)) {
            g_joyFailStreak = 0;
            g_state.rawX    = rx;
            g_state.rawY    = ry;

            int32_t dx = (int32_t)rx - g_state.centerX;
            int32_t dy = (int32_t)g_state.centerY - ry;  // ADC piu' basso = leva in SU
            if (JOY_SWAP_XY) {
                const int32_t t = dx;
                dx              = dy;
                dy              = t;
            }
            if (JOY_INVERT_X) dx = -dx;
            if (JOY_INVERT_Y) dy = -dy;

            float x = normAxis(dx, g_spanPosX, g_spanNegX);
            float y = normAxis(dy, g_spanPosY, g_spanNegY);
            float m = sqrtf(x * x + y * y);
            if (m > 1.f) {
                x /= m;
                y /= m;
                m = 1.f;
            }
            g_state.x         = x;
            g_state.y         = y;
            g_state.magnitude = m;
            g_state.angleDeg  = atan2f(y, x) * 180.f / PI;
            if (g_state.angleDeg < 0) g_state.angleDeg += 360.f;
            g_state.dir = (m < JOY_DEADZONE) ? JoyDir::Center : dirFromAngle(g_state.angleDeg);
            if (g_state.calibrated) {  // senza centro valido la leva non comanda nulla
                sx = shapeAxis(x);
                sy = shapeAxis(y);
            }

            // pulsante (letto a parte: un errore sul pulsante non scarta gli assi)
            // click = modalita' successiva, pressione lunga = HOME
            bool btn;
            if (g_joy.readButton(btn)) {
                g_state.button = btn;
                if (btn && !g_btnPrev) {
                    g_btnDownMs = now;
                    g_longFired = false;
                }
                if (btn && !g_longFired && now - g_btnDownMs >= JOY_LONGPRESS_MS) {
                    g_longFired = true;
                    cmds |= CMD_HOME;
                }
                if (!btn && g_btnPrev && !g_longFired) cmds |= CMD_NEXT_MODE;
                g_btnPrev = btn;
            } else {
                g_state.button = g_btnPrev;  // stato precedente, nessun evento
                g_state.joyErrors++;
            }
        } else {
            g_state.joyErrors++;
            if (++g_joyFailStreak >= 5) {
                g_state.joyOk = false;  // tutti i servo si fermano finche' non torna
                logPrintf("[JOY] perso il collegamento\n");
            }
        }
    }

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
    // muovere decisamente la leva interrompe il ritorno a HOME
    if (g_state.homing && !(cmds & CMD_HOME) && (fabsf(sx) > 0.5f || fabsf(sy) > 0.5f)) {
        g_state.homing = false;
    }

    // --- aggiornamento giunti ---
    const ModeConfig& mode     = MODES[g_state.mode];
    const bool        inputOn  = g_state.joyOk && g_state.calibrated && !g_state.paused;
    bool              allHome  = true;
    for (int i = 0; i < NUM_SERVOS; ++i) {
        const ServoConfig& c = SERVOS[i];
        JointRuntime&      j = g_joint[i];
        float in = 0;
        if (inputOn) {
            if (mode.xServo == i) in = sx;
            else if (mode.yServo == i) in = sy;
        }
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

    // --- LED del joystick: colore della modalita' (rosso in pausa) ---
    if (g_state.joyOk) {
        const uint32_t want =
            scaleColor(g_state.paused ? LED_COLOR_PAUSE : mode.ledColor, LED_BRIGHTNESS);
        if (want != g_ledSent && g_joy.setLed(want)) g_ledSent = want;
    }

    // --- debug seriale ---
    if (DEBUG_SERIAL && now - g_lastDebugMs >= 250) {
        g_lastDebugMs = now;
        // una sola riga, scritta tutta insieme (o scartata se il PC non sta leggendo)
        char line[200];
        int  n = snprintf(line, sizeof(line),
                          "joy=%d srv=%d raw=%5u,%5u xy=%+.2f,%+.2f %-12s btn=%d mode=%d%s%s",
                          g_state.joyOk, g_state.servoOk, g_state.rawX, g_state.rawY, g_state.x,
                          g_state.y, Arm::dirName(g_state.dir), g_state.button, g_state.mode + 1,
                          g_state.paused ? " PAUSA" : "", g_state.homing ? " HOME" : "");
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

    g_joy.begin(&M5.Ex_I2C, JOY2_I2C_ADDR, I2C_FREQ_HZ);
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
void requestRecalibrate() { g_cmds.fetch_or(CMD_RECAL); }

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
