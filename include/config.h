// =============================================================================
//  config.h - TUTTE le impostazioni del braccio robotico in un unico posto
// =============================================================================
//  Hardware:
//    - M5Stack CoreS3 SE
//    - Unit 8Servos (I2C 0x25) collegato alla Port A tramite Mini HUB
//    - 2 x Joystick2 Unit collegati alla Port A tramite Mini HUB:
//        Joystick 1 = I2C 0x63 (indirizzo di fabbrica)
//        Joystick 2 = I2C 0x64 (va impostato una volta, vedi README)
//    - CH0, CH1, CH2, CH5 : Servo Kit 180°  (servo di posizione)
//    - CH3, CH4           : Servo Kit 360°  (servo a rotazione continua)
// =============================================================================
#pragma once

#include <stdint.h>

// -----------------------------------------------------------------------------
//  Bus I2C esterno (Port A rossa della CoreS3 / CoreS3 SE: SDA = G2, SCL = G1)
// -----------------------------------------------------------------------------
#define PORTA_SDA_PIN 2
#define PORTA_SCL_PIN 1
#define I2C_FREQ_HZ   100000   // 100 kHz: prudente e piu' che sufficiente

#define SERVO8_I2C_ADDR 0x25   // Unit 8Servos (default)
#define JOY1_I2C_ADDR   0x63   // Joystick 1 (indirizzo di fabbrica del Joystick2 Unit)
#define JOY2_I2C_ADDR   0x64   // Joystick 2 (indirizzo da impostare una volta dal display)

constexpr int     NUM_JOY            = 2;
constexpr uint8_t JOY_ADDR[NUM_JOY]  = {JOY1_I2C_ADDR, JOY2_I2C_ADDR};

// -----------------------------------------------------------------------------
//  Joystick
// -----------------------------------------------------------------------------
// Convenzione del programma: X positivo = DESTRA, Y positivo = SU.
// Se sul display la direzione risulta invertita rispetto al movimento reale
// della leva, cambia questi valori (dipende da come e' montato il joystick).
// Un valore per joystick: {Joystick 1, Joystick 2}.
constexpr bool JOY_INVERT_X[NUM_JOY] = {false, false};
constexpr bool JOY_INVERT_Y[NUM_JOY] = {false, false};
constexpr bool JOY_SWAP_XY[NUM_JOY]  = {false, false};

#define JOY_DEADZONE      0.10f  // zona morta centrale (0..1 della corsa)
#define JOY_EXPO          0.60f  // 0 = lineare, 1 = cubica (piu' precisione vicino al centro)
#define JOY_INITIAL_SPAN  20000  // escursione iniziale stimata (si adatta da sola spingendo la leva a fondo)
#define JOY_LONGPRESS_MS  1000   // pressione lunga del pulsante (di uno dei due joystick) = HOME
#define JOY_I2C_GAP_US    1000   // pausa tra transazioni I2C verso il joystick (come UIFlow2)

// -----------------------------------------------------------------------------
//  Ciclo di controllo
// -----------------------------------------------------------------------------
#define CONTROL_PERIOD_MS    20     // 50 Hz
#define HOME_SPEED_DEG_S     45.0f  // velocita' di ritorno alla posizione HOME
#define SERVO_STAGGER_MS     200    // all'avvio i servo 180° si attivano uno alla volta (meno picco di corrente)
#define SERVO_REFRESH_MS     1000   // riscrive comunque gli impulsi ogni N ms
#define DEBUG_SERIAL         true   // stampa lo stato sul monitor seriale (115200)

// -----------------------------------------------------------------------------
//  Definizione dei servo
// -----------------------------------------------------------------------------
enum class ServoKind : uint8_t { Positional180, Continuous360 };

struct ServoConfig {
    const char* name;       // nome mostrato sul display
    uint8_t     channel;    // canale della Unit 8Servos (0..7)
    ServoKind   kind;
    bool        invert;     // inverte il verso di movimento
    // --- solo servo 180° ---
    uint16_t pulseMinUs;    // impulso a 0°
    uint16_t pulseMaxUs;    // impulso a 180°
    float    minDeg;        // limite software minimo (protegge la meccanica)
    float    maxDeg;        // limite software massimo
    float    homeDeg;       // posizione di riposo / HOME
    float    maxSpeedDegS;  // velocita' con la leva a fondo corsa
    // --- solo servo 360° ---
    uint16_t stopUs;        // impulso di fermo (regolalo se il servo "striscia" da fermo)
    uint16_t spanUs;        // +/- us rispetto a stopUs alla massima velocita'
};

// Servo di posizione 180° (Servo Kit 180: 500..2500 us = 0..180°)
constexpr ServoConfig servo180(const char* name, uint8_t ch, float minDeg, float maxDeg,
                               float homeDeg, float speedDegS, bool invert = false) {
    return ServoConfig{name, ch, ServoKind::Positional180, invert,
                       500, 2500, minDeg, maxDeg, homeDeg, speedDegS,
                       1500, 0};
}

// Servo a rotazione continua 360° (Servo Kit 360: 1500 us = fermo)
constexpr ServoConfig servo360(const char* name, uint8_t ch, uint16_t stopUs = 1500,
                               uint16_t spanUs = 500, bool invert = false) {
    return ServoConfig{name, ch, ServoKind::Continuous360, invert,
                       500, 2500, 0, 0, 0, 0,
                       stopUs, spanUs};
}

// Rinomina i giunti come preferisci e regola i limiti in base al tuo braccio.
// L'ordine dell'elenco e' quello mostrato sul display (massimo 6 servo).
// Per le pinze regola minDeg / maxDeg in modo che a fine corsa non forzino.
//                           nome         CH  min  max  home  vel°/s
constexpr ServoConfig SERVOS[] = {
    servo180("Pinza 1",      0,   0, 180,  90,  120),   // indice 0
    servo180("Pinza 2",      1,   0, 180,  90,  120),   // indice 1
    servo180("Rotazione",    2,   0, 180,  90,   90),   // indice 2
    servo180("Inclinazione", 5,   0, 180,  90,   90),   // indice 3
    servo360("Base",         3),                        // indice 4
    servo360("Polso",        4),                        // indice 5
};
constexpr int NUM_SERVOS = sizeof(SERVOS) / sizeof(SERVOS[0]);

// -----------------------------------------------------------------------------
//  Modalita' di controllo
// -----------------------------------------------------------------------------
// Ogni joystick ha 2 assi: ogni modalita' assegna gli assi X (SINISTRA/DESTRA) e
// Y (SU/GIU) dei due joystick a un servo (indice nell'array SERVOS, -1 = nessuno).
// Si cambia modalita' con un click sul pulsante di uno dei due joystick o con il
// tasto MODO sul display.
struct ModeConfig {
    const char* name;
    int8_t      axis[NUM_JOY][2];  // axis[joystick][0 = X, 1 = Y]
    uint32_t    ledColor;          // colore LED dei joystick (0xRRGGBB)
};

//                         Joystick 1      Joystick 2
//                         { X,  Y }       { X,  Y }
constexpr ModeConfig MODES[] = {
    {"ROT + INCL",   {{2, 0}, {3, 1}}, 0x00FF40},  // verde: rotazione, inclinazione, pinze
    {"BASE + POLSO", {{4, 0}, {5, 1}}, 0x0060FF},  // blu: servo 360°, pinze
};
constexpr int NUM_MODES = sizeof(MODES) / sizeof(MODES[0]);

// -----------------------------------------------------------------------------
//  Controlli di coerenza della configurazione (errore di compilazione se sbagliata)
// -----------------------------------------------------------------------------
constexpr bool servoValid(const ServoConfig& s) {
    return s.channel <= 7 &&
           (s.kind != ServoKind::Positional180 ||
            (s.minDeg >= 0 && s.maxDeg <= 180 && s.minDeg < s.maxDeg && s.homeDeg >= s.minDeg &&
             s.homeDeg <= s.maxDeg && s.pulseMinUs < s.pulseMaxUs)) &&
           (s.kind != ServoKind::Continuous360 || (s.stopUs >= 1000 && s.stopUs <= 2000 && s.spanUs <= 1000));
}
constexpr bool servosValid(int i = 0) {
    return i >= NUM_SERVOS || (servoValid(SERVOS[i]) && servosValid(i + 1));
}
constexpr bool channelsUnique(int i = 0, int j = 1) {
    return i >= NUM_SERVOS ? true
         : j >= NUM_SERVOS ? channelsUnique(i + 1, i + 2)
         : (SERVOS[i].channel != SERVOS[j].channel && channelsUnique(i, j + 1));
}
// asse k (0..2*NUM_JOY-1) della modalita' m
constexpr int8_t modeAxis(int m, int k) { return MODES[m].axis[k / 2][k % 2]; }
constexpr int    NUM_AXES = NUM_JOY * 2;
constexpr bool axesValid(int m, int k = 0) {
    return k >= NUM_AXES || (modeAxis(m, k) >= -1 && modeAxis(m, k) < NUM_SERVOS && axesValid(m, k + 1));
}
// nella stessa modalita' un servo puo' essere comandato da un solo asse
constexpr bool axesUnique(int m, int i = 0, int j = 1) {
    return i >= NUM_AXES ? true
         : j >= NUM_AXES ? axesUnique(m, i + 1, i + 2)
         : ((modeAxis(m, i) < 0 || modeAxis(m, i) != modeAxis(m, j)) && axesUnique(m, i, j + 1));
}
constexpr bool modesValid(int m = 0) {
    return m >= NUM_MODES || (axesValid(m) && axesUnique(m) && modesValid(m + 1));
}
static_assert(NUM_SERVOS >= 1 && NUM_SERVOS <= 6, "SERVOS: da 1 a 6 servo (il display ne mostra 6)");
static_assert(NUM_MODES >= 1, "MODES: serve almeno una modalita'");
static_assert(servosValid(), "SERVOS: canale > 7, limiti min/max/home o impulsi non validi");
static_assert(channelsUnique(), "SERVOS: due servo sullo stesso canale");
static_assert(modesValid(), "MODES: ogni asse deve essere -1 o un indice valido di SERVOS, e un servo puo' avere un solo asse per modalita'");
static_assert(JOY1_I2C_ADDR != JOY2_I2C_ADDR && JOY2_I2C_ADDR < 0x78 && JOY2_I2C_ADDR != SERVO8_I2C_ADDR,
              "indirizzi I2C dei joystick non validi");

#define LED_BRIGHTNESS   40          // 0..255, luminosita' LED dei joystick
#define LED_COLOR_PAUSE  0xFF0000    // rosso quando il braccio e' in PAUSA
