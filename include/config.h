// =============================================================================
//  config.h - impostazioni fisse e VALORI DI FABBRICA del braccio robotico
// =============================================================================
//  Hardware:
//    - M5Stack CoreS3 SE oppure M5Stack Core2
//    - Unit 8Servos (I2C 0x25) oppure Unit 8Servos2 (0x25..0x34), alla Port A tramite Mini HUB
//    - 2 x Joystick2 Unit collegati alla Port A tramite Mini HUB:
//        Joystick 1 = I2C 0x63 (indirizzo di fabbrica)
//        Joystick 2 = I2C 0x64 (va impostato una volta, vedi README)
//    - IMU Unit MPU6886 (I2C 0x68), opzionale (sulla Core2 si puo' usare l'IMU interna)
//    - CH0, CH1, CH2, CH5 : Servo Kit 180°  (servo di posizione)
//    - CH3, CH4           : Servo Kit 360°  (servo a rotazione continua)
//
//  I parametri dei servo, dei joystick, l'assegnazione degli assi e l'IMU si
//  modificano dal MENU a schermo e vengono salvati nella memoria interna della
//  CoreS3. I valori qui sotto sono quelli "di fabbrica": vengono usati al primo
//  avvio e con "VALORI DI FABBRICA" nel menu SISTEMA.
// =============================================================================
#pragma once

#include <stdint.h>

// -----------------------------------------------------------------------------
//  Bus I2C esterno (Port A rossa)
// -----------------------------------------------------------------------------
// I pin vengono presi da M5Unified in base alla scheda (CoreS3: G2/G1, Core2: G32/G33);
// questi valori servono solo se la scheda non e' riconosciuta.
#define PORTA_SDA_PIN 2
#define PORTA_SCL_PIN 1
#define I2C_FREQ_HZ   100000   // 100 kHz: prudente e piu' che sufficiente

#define SERVO8_I2C_ADDR 0x25   // Unit 8Servos / 8Servos2 (indirizzo di fabbrica)
#define SERVO8_ADDR_MIN 0x25   // 8Servos2: selettore rotativo 0..F = 0x25..0x34
#define SERVO8_ADDR_MAX 0x34

// Unit 8Servos2 Chain: seriale UART sulla Port C (blu). I pin vengono presi da M5Unified
// in base alla scheda (CoreS3: RX G18 / TX G17, Core2: RX G13 / TX G14); questi valori
// servono solo se la scheda non e' riconosciuta.
#define CHAIN_RX_PIN 18
#define CHAIN_TX_PIN 17
#define CHAIN_ID_MIN 1   // posizione nella catena: 1 = prima unit collegata alla scheda
#define CHAIN_ID_MAX 8
#define JOY1_I2C_ADDR   0x63   // Joystick 1 (indirizzo di fabbrica del Joystick2 Unit)
#define JOY2_I2C_ADDR   0x64   // Joystick 2 (indirizzo da impostare una volta dal display)
#define IMU_I2C_ADDR    0x68   // IMU Unit MPU6886

constexpr int     NUM_JOY            = 2;
constexpr uint8_t JOY_ADDR[NUM_JOY]  = {JOY1_I2C_ADDR, JOY2_I2C_ADDR};
constexpr int     NUM_CH             = 8;  // canali della Unit 8Servos

// -----------------------------------------------------------------------------
//  Joystick (parametri fissi)
// -----------------------------------------------------------------------------
// Convenzione del programma: X positivo = DESTRA, Y positivo = SU.
#define JOY_INITIAL_SPAN  20000  // escursione iniziale stimata (si adatta da sola spingendo la leva a fondo)
#define JOY_LONGPRESS_MS  1000   // pressione lunga del pulsante (di uno dei due joystick) = HOME
#define JOY_I2C_GAP_US    1000   // pausa tra transazioni I2C verso il joystick (come UIFlow2)

// -----------------------------------------------------------------------------
//  Ciclo di controllo (parametri fissi)
// -----------------------------------------------------------------------------
#define CONTROL_PERIOD_MS    20     // 50 Hz
#define VIRTUAL_JOY_TIMEOUT_MS 300  // joystick a video: senza aggiornamenti lo stick torna al centro
#define PREVIEW_SPEED_DEG_S  45.0f  // velocita' del servo mentre regoli min/max/HOME nel menu
#define SERVO_STAGGER_MS     200    // all'avvio i servo 180° si attivano uno alla volta (meno picco di corrente)
#define SERVO_REFRESH_MS     1000   // riscrive comunque gli impulsi ogni N ms
#define DEBUG_SERIAL         true   // stampa lo stato sul monitor seriale (115200)

// -----------------------------------------------------------------------------
//  Servo: valori di fabbrica per ognuno degli 8 canali
// -----------------------------------------------------------------------------
enum class ServoKind : uint8_t { Unused = 0, Positional180 = 1, Continuous360 = 2 };

struct ServoConfig {
    const char* name;       // nome mostrato sul display
    ServoKind   kind;
    bool        invert;     // inverte il verso di movimento
    bool        autoHome;   // 180°: rilasciando la leva il servo torna da solo in HOME
    // --- solo servo 180° ---
    uint16_t pulseMinUs;    // impulso a 0°
    uint16_t pulseMaxUs;    // impulso a 180°
    uint8_t  minDeg;        // limite software minimo (protegge la meccanica)
    uint8_t  maxDeg;        // limite software massimo
    uint8_t  homeDeg;       // posizione di riposo / HOME
    uint16_t speedDegS;     // velocita' con la leva a fondo corsa
    // --- solo servo 360° ---
    uint16_t stopUs;        // impulso di fermo (regolalo se il servo "striscia" da fermo)
    uint16_t spanUs;        // +/- us rispetto a stopUs alla massima velocita'
};

// Servo di posizione 180° (Servo Kit 180: 500..2500 us = 0..180°)
constexpr ServoConfig servo180(const char* name, uint8_t minDeg, uint8_t maxDeg, uint8_t homeDeg,
                               uint16_t speedDegS, bool autoHome = false) {
    return ServoConfig{name, ServoKind::Positional180, false, autoHome,
                       500, 2500, minDeg, maxDeg, homeDeg, speedDegS, 1500, 500};
}

// Servo a rotazione continua 360° (Servo Kit 360: 1500 us = fermo)
constexpr ServoConfig servo360(const char* name, uint16_t stopUs = 1500, uint16_t spanUs = 500) {
    return ServoConfig{name, ServoKind::Continuous360, false, false,
                       500, 2500, 0, 180, 90, 90, stopUs, spanUs};
}

// Canale non usato (si puo' attivare dal menu: parte con questi valori da servo 180°)
constexpr ServoConfig unusedCh(const char* name) {
    return ServoConfig{name, ServoKind::Unused, false, false,
                       500, 2500, 0, 180, 90, 90, 1500, 500};
}

// Un elemento per canale, nell'ordine CH0..CH7.
// Il nome si cambia solo qui (sul touch non c'e' una tastiera).
//                                  nome          min  max  home  vel°/s
constexpr ServoConfig SERVO_DEFAULTS[NUM_CH] = {
    servo180("Pinza 1",               0, 180,  90,  120),   // CH0
    servo180("Pinza 2",               0, 180,  90,  120),   // CH1
    servo180("Rotazione",             0, 180,  90,   90),   // CH2
    servo360("Base"),                                       // CH3
    servo360("Polso"),                                      // CH4
    servo180("Inclinazione",          0, 180,  90,   90),   // CH5
    unusedCh("Servo CH6"),                                  // CH6
    unusedCh("Servo CH7"),                                  // CH7
};

#define DEFAULT_HOME_SPEED_DEG_S  45    // velocita' di ritorno in HOME (tasto HOME / homing)
#define DEFAULT_JOY_DEADZONE_PCT  10    // zona morta centrale della leva (%)
#define DEFAULT_JOY_EXPO_PCT      60    // 0 = lineare, 100 = cubica (piu' precisione vicino al centro)

// -----------------------------------------------------------------------------
//  Modalita' di controllo
// -----------------------------------------------------------------------------
// Ogni joystick ha 2 assi: ogni modalita' assegna gli assi X (SINISTRA/DESTRA) e
// Y (SU/GIU) dei due joystick a un CANALE (0..7, -1 = nessuno). Nome e colore
// sono fissi; l'assegnazione degli assi si cambia anche dal menu ASSI.
struct ModeConfig {
    const char* name;
    int8_t      axis[NUM_JOY][2];  // axis[joystick][0 = X, 1 = Y] = canale
    uint32_t    ledColor;          // colore LED dei joystick (0xRRGGBB)
};

//                         Joystick 1      Joystick 2
//                         { X,  Y }       { X,  Y }
constexpr ModeConfig MODES[] = {
    {"ROT + INCL",   {{2, 0}, {5, 1}}, 0x00FF40},  // verde: rotazione, inclinazione, pinze
    {"BASE + POLSO", {{3, 0}, {4, 1}}, 0x0060FF},  // blu: servo 360°, pinze
};
constexpr int NUM_MODES = sizeof(MODES) / sizeof(MODES[0]);

// -----------------------------------------------------------------------------
//  IMU (valori di fabbrica)
// -----------------------------------------------------------------------------
#define DEFAULT_IMU_ENABLED     false
#define DEFAULT_IMU_PITCH_CH    5     // inclinazione avanti/indietro -> canale (-1 = nessuno)
#define DEFAULT_IMU_ROLL_CH     2     // inclinazione laterale -> canale (-1 = nessuno)
#define DEFAULT_IMU_SENS_X10    10    // gradi servo per grado di inclinazione x10 (10 = 1.0)
#define DEFAULT_IMU_FILTER      5     // 1 = nessun filtro, 10 = molto filtrato (piu' lento)
#define DEFAULT_IMU_SOURCE      0     // 0 = IMU Unit esterna (0x68), 1 = IMU interna della scheda (Core2)

#define DEFAULT_SERVO_MODEL     0     // 0 = Unit 8Servos (STM32F030), 1 = Unit 8Servos2 (STM32G031),
                                      // 2 = Unit 8Servos2 Chain su Port C, 3 = Chain su Port A
                                      //     (la Port A diventa seriale: niente Joystick2/IMU Unit I2C)

// -----------------------------------------------------------------------------
//  Controlli di coerenza dei valori di fabbrica (errore di compilazione se sbagliati)
// -----------------------------------------------------------------------------
constexpr bool servoValid(const ServoConfig& s) {
    return s.minDeg < s.maxDeg && s.maxDeg <= 180 && s.homeDeg >= s.minDeg && s.homeDeg <= s.maxDeg &&
           s.pulseMinUs < s.pulseMaxUs && s.speedDegS > 0 && s.stopUs >= 1000 && s.stopUs <= 2000 &&
           s.spanUs <= 1000;
}
constexpr bool servosValid(int i = 0) {
    return i >= NUM_CH || (servoValid(SERVO_DEFAULTS[i]) && servosValid(i + 1));
}
// asse k (0..2*NUM_JOY-1) della modalita' m
constexpr int8_t modeAxis(int m, int k) { return MODES[m].axis[k / 2][k % 2]; }
constexpr int    NUM_AXES = NUM_JOY * 2;
constexpr bool axisOk(int8_t ch) {
    return ch == -1 || (ch >= 0 && ch < NUM_CH && SERVO_DEFAULTS[ch].kind != ServoKind::Unused);
}
constexpr bool axesValid(int m, int k = 0) {
    return k >= NUM_AXES || (axisOk(modeAxis(m, k)) && axesValid(m, k + 1));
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
constexpr bool imuChOk(int ch) {
    return ch == -1 || (ch >= 0 && ch < NUM_CH && SERVO_DEFAULTS[ch].kind == ServoKind::Positional180);
}
static_assert(NUM_MODES >= 1 && NUM_MODES <= 4, "MODES: da 1 a 4 modalita'");
static_assert(servosValid(), "SERVO_DEFAULTS: limiti min/max/home, velocita' o impulsi non validi");
static_assert(modesValid(), "MODES: ogni asse deve essere -1 o un canale usato, e un servo puo' avere un solo asse per modalita'");
static_assert(imuChOk(DEFAULT_IMU_PITCH_CH) && imuChOk(DEFAULT_IMU_ROLL_CH) &&
                  (DEFAULT_IMU_PITCH_CH == -1 || DEFAULT_IMU_PITCH_CH != DEFAULT_IMU_ROLL_CH),
              "IMU: i canali devono essere -1 o servo 180° diversi tra loro");
static_assert(JOY1_I2C_ADDR != JOY2_I2C_ADDR && JOY2_I2C_ADDR < 0x78 && JOY2_I2C_ADDR != SERVO8_I2C_ADDR &&
                  IMU_I2C_ADDR != JOY1_I2C_ADDR && IMU_I2C_ADDR != JOY2_I2C_ADDR && IMU_I2C_ADDR != SERVO8_I2C_ADDR,
              "indirizzi I2C non validi o ripetuti");

#define LED_BRIGHTNESS   40          // 0..255, luminosita' LED dei joystick
#define LED_COLOR_PAUSE  0xFF0000    // rosso quando il braccio e' in PAUSA
