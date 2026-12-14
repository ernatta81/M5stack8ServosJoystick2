#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>

#include <atomic>

#include "serial_log.h"

namespace {

constexpr const char* NVS_NAMESPACE = "braccio";
constexpr const char* NVS_KEY       = "cfg";
// Cambia MAGIC ogni volta che cambia la struttura di SettingsData (anche solo l'ordine
// dei campi): i dati salvati con la struttura vecchia verranno ignorati.
constexpr uint32_t    MAGIC         = 0x42524332;  // "BRC2" (aggiunti controller servo e sorgente IMU)

// blocco salvato: intestazione + dati + controllo
struct Stored {
    uint32_t     magic;
    uint16_t     size;      // sizeof(SettingsData): cambia se cambia la struttura
    uint16_t     reserved;
    SettingsData data;
    uint32_t     crc;
};

SemaphoreHandle_t     g_mutex = nullptr;
SettingsData          g_cur;
SettingsData          g_saved;
bool                  g_fromFlash = false;
std::atomic<uint32_t> g_rev{1};

uint32_t crc32(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFF;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

template <typename T>
T clampv(T v, T lo, T hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

void lock() { xSemaphoreTake(g_mutex, portMAX_DELAY); }
void unlock() { xSemaphoreGive(g_mutex); }

bool readFlash(SettingsData& out) {
    Preferences p;
    if (!p.begin(NVS_NAMESPACE, true)) return false;
    Stored    s;
    const bool ok = p.getBytesLength(NVS_KEY) == sizeof(s) && p.getBytes(NVS_KEY, &s, sizeof(s)) == sizeof(s);
    p.end();
    if (!ok || s.magic != MAGIC || s.size != sizeof(SettingsData)) return false;
    if (crc32((const uint8_t*)&s.data, sizeof(s.data)) != s.crc) return false;
    out = s.data;
    return true;
}

}  // namespace

namespace Settings {

const char* channelName(int ch) {
    return (ch >= 0 && ch < NUM_CH) ? SERVO_DEFAULTS[ch].name : "-";
}

void factory(SettingsData& d) {
    memset(&d, 0, sizeof(d));  // anche i byte di riempimento: il CRC resta stabile
    for (int i = 0; i < NUM_CH; ++i) {
        const ServoConfig& c = SERVO_DEFAULTS[i];
        ServoSettings&     s = d.servo[i];
        s.kind       = (uint8_t)c.kind;
        s.invert     = c.invert;
        s.autoHome   = c.autoHome;
        s.minDeg     = c.minDeg;
        s.maxDeg     = c.maxDeg;
        s.homeDeg    = c.homeDeg;
        s.speedDegS  = c.speedDegS;
        s.pulseMinUs = c.pulseMinUs;
        s.pulseMaxUs = c.pulseMaxUs;
        s.stopUs     = c.stopUs;
        s.spanUs     = c.spanUs;
    }
    for (int k = 0; k < NUM_JOY; ++k) d.joy[k] = JoySettings{0, 0, 0};
    d.deadzonePct   = DEFAULT_JOY_DEADZONE_PCT;
    d.expoPct       = DEFAULT_JOY_EXPO_PCT;
    d.homeSpeedDegS = DEFAULT_HOME_SPEED_DEG_S;
    for (int m = 0; m < NUM_MODES; ++m)
        for (int k = 0; k < NUM_JOY; ++k)
            for (int a = 0; a < 2; ++a) d.axis[m][k][a] = MODES[m].axis[k][a];
    d.imu.enabled     = DEFAULT_IMU_ENABLED;
    d.imu.pitchCh     = DEFAULT_IMU_PITCH_CH;
    d.imu.rollCh      = DEFAULT_IMU_ROLL_CH;
    d.imu.sensX10     = DEFAULT_IMU_SENS_X10;
    d.imu.filter      = DEFAULT_IMU_FILTER;
    d.imu.invertPitch = 0;
    d.imu.invertRoll  = 0;
    d.imu.source      = DEFAULT_IMU_SOURCE;
    d.servoModel      = DEFAULT_SERVO_MODEL;
    d.servoAddr       = SERVO8_I2C_ADDR;
}

void sanitize(SettingsData& d) {
    for (int i = 0; i < NUM_CH; ++i) {
        ServoSettings& s = d.servo[i];
        if (s.kind > (uint8_t)ServoKind::Continuous360) s.kind = (uint8_t)ServoKind::Unused;
        s.invert     = s.invert ? 1 : 0;
        s.autoHome   = s.autoHome ? 1 : 0;
        s.maxDeg     = clampv<uint8_t>(s.maxDeg, 1, 180);
        s.minDeg     = clampv<uint8_t>(s.minDeg, 0, s.maxDeg - 1);
        s.homeDeg    = clampv<uint8_t>(s.homeDeg, s.minDeg, s.maxDeg);
        s.speedDegS  = clampv<uint16_t>(s.speedDegS, 10, 360);
        s.pulseMinUs = clampv<uint16_t>(s.pulseMinUs, 400, 1400);
        s.pulseMaxUs = clampv<uint16_t>(s.pulseMaxUs, 1600, 2600);
        s.stopUs     = clampv<uint16_t>(s.stopUs, 1300, 1700);
        s.spanUs     = clampv<uint16_t>(s.spanUs, 50, 1000);
    }
    for (int k = 0; k < NUM_JOY; ++k) {
        d.joy[k].invertX = d.joy[k].invertX ? 1 : 0;
        d.joy[k].invertY = d.joy[k].invertY ? 1 : 0;
        d.joy[k].swapXY  = d.joy[k].swapXY ? 1 : 0;
    }
    d.deadzonePct   = clampv<uint8_t>(d.deadzonePct, 0, 30);
    d.expoPct       = clampv<uint8_t>(d.expoPct, 0, 100);
    d.homeSpeedDegS = clampv<uint16_t>(d.homeSpeedDegS, 10, 180);

    // assi: canale valido e un solo asse per canale in ogni modalita'.
    // (un asse su un canale "non usato" resta memorizzato ma viene ignorato: cosi' l'assegnazione
    //  non si perde se il canale viene disattivato e poi riattivato)
    for (int m = 0; m < NUM_MODES; ++m) {
        int8_t* ax = &d.axis[m][0][0];
        for (int k = 0; k < NUM_JOY * 2; ++k) {
            if (ax[k] < -1 || ax[k] >= NUM_CH) ax[k] = -1;
            for (int j = 0; j < k; ++j) {
                if (ax[k] >= 0 && ax[j] == ax[k]) ax[k] = -1;
            }
        }
    }

    // IMU: due canali diversi (agisce solo se il canale e' un servo 180°, controllato a runtime)
    ImuSettings& u = d.imu;
    u.enabled      = u.enabled ? 1 : 0;
    auto imuCh     = [&](int8_t ch) -> int8_t { return (ch >= 0 && ch < NUM_CH) ? ch : -1; };
    u.pitchCh     = imuCh(u.pitchCh);
    u.rollCh      = imuCh(u.rollCh);
    if (u.rollCh >= 0 && u.rollCh == u.pitchCh) u.rollCh = -1;
    u.sensX10     = clampv<uint8_t>(u.sensX10, 5, 30);
    u.filter      = clampv<uint8_t>(u.filter, 1, 10);
    u.invertPitch = u.invertPitch ? 1 : 0;
    u.invertRoll  = u.invertRoll ? 1 : 0;
    u.source      = u.source == (uint8_t)ImuSource::Internal ? 1 : 0;

    // controller servo: 8Servos ha l'indirizzo fisso 0x25, 8Servos2 da 0x25 a 0x34,
    // 8Servos2 Chain usa la posizione nella catena (1..8)
    if (d.servoModel >= CTRL_COUNT) d.servoModel = CTRL_8SERVOS;
    if (d.servoModel == CTRL_8SERVOS) d.servoAddr = SERVO8_I2C_ADDR;
    else if (d.servoModel == CTRL_8SERVOS2) d.servoAddr = clampv<uint8_t>(d.servoAddr, SERVO8_ADDR_MIN, SERVO8_ADDR_MAX);
    else d.servoAddr = clampv<uint8_t>(d.servoAddr, CHAIN_ID_MIN, CHAIN_ID_MAX);
}

void begin() {
    g_mutex = xSemaphoreCreateMutex();
    SettingsData d;
    factory(d);  // azzera anche il riempimento
    g_fromFlash = readFlash(d);
    if (!g_fromFlash) factory(d);
    sanitize(d);
    g_cur   = d;
    g_saved = d;
    logPrintf("[CFG] impostazioni: %s\n", g_fromFlash ? "memoria interna" : "valori di fabbrica");
}

void get(SettingsData& out) {
    lock();
    out = g_cur;
    unlock();
}

void set(const SettingsData& in) {
    SettingsData d = in;
    sanitize(d);
    lock();
    g_cur = d;
    unlock();
    g_rev.fetch_add(1);
}

uint32_t revision() { return g_rev.load(); }

bool dirty() {
    lock();
    const bool d = memcmp(&g_cur, &g_saved, sizeof(SettingsData)) != 0;
    unlock();
    return d;
}

bool save() {
    Stored s;
    memset(&s, 0, sizeof(s));
    lock();
    s.data = g_cur;
    unlock();
    s.magic = MAGIC;
    s.size  = sizeof(SettingsData);
    s.crc   = crc32((const uint8_t*)&s.data, sizeof(s.data));

    Preferences p;
    bool        ok = p.begin(NVS_NAMESPACE, false) && p.putBytes(NVS_KEY, &s, sizeof(s)) == sizeof(s);
    p.end();
    if (ok) {
        lock();
        g_saved = s.data;
        unlock();
        g_fromFlash = true;
    }
    logPrintf("[CFG] salvataggio %s\n", ok ? "OK" : "FALLITO");
    return ok;
}

void revert() {
    lock();
    const SettingsData d = g_saved;
    unlock();
    set(d);
}

bool loadedFromFlash() { return g_fromFlash; }

}  // namespace Settings
