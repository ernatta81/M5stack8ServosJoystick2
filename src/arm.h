// Controller del braccio robotico.
// Gira in un task FreeRTOS dedicato (50 Hz): legge i due joystick, muove i servo
// e pubblica uno "snapshot" dello stato che la UI disegna sul display.
#pragma once

#include <stdint.h>

#include "config.h"

enum class JoyDir : uint8_t { Center, N, NE, E, SE, S, SW, W, NW };

struct ServoStatus {
    float    value;  // 180°: angolo in gradi | 360°: velocita' -1..+1
    uint16_t pulse;  // impulso inviato in us
};

// Stato di un joystick
struct JoyStatus {
    bool     ok         = false;
    uint8_t  fw         = 0;
    uint32_t errors     = 0;
    bool     calibrated = false;
    uint16_t rawX = 0, rawY = 0;
    uint16_t centerX = 32768, centerY = 32768;
    float    x = 0, y = 0;      // posizione normalizzata -1..+1 (X+ = destra, Y+ = su)
    float    magnitude = 0;     // 0..1
    float    angleDeg = 0;      // 0 = destra, 90 = su
    JoyDir   dir = JoyDir::Center;
    bool     button = false;
};

// Esito del cambio di indirizzo del joystick 2
enum class AddrResult : int8_t {
    None = 0,
    Ok,           // indirizzo cambiato
    NoJoystick,   // nessun joystick all'indirizzo di fabbrica
    AlreadySet,   // c'e' gia' un joystick all'indirizzo del joystick 2
    WriteFailed,  // il joystick non ha accettato il comando
};

struct ArmSnapshot {
    // collegamenti
    bool     servoOk        = false;
    uint8_t  servoFw        = 0;
    uint32_t servoErrors    = 0;
    uint8_t  i2cFound[16]   = {};  // indirizzi trovati sulla Port A (diagnostica)
    uint8_t  i2cFoundCount  = 0;
    uint32_t loopCount      = 0;   // cicli del task di controllo (diagnostica: deve aumentare)

    // joystick
    JoyStatus joy[NUM_JOY];

    // stato braccio
    uint8_t  mode    = 0;
    bool     paused  = false;
    bool     homing  = false;
    bool     menuActive = false;  // menu impostazioni aperto: leve e IMU non comandano
    bool     virtualJoy = false;  // joystick a video attivi (sostituiscono le leve fisiche)
    bool     portAChain = false;  // Port A usata come seriale per la 8Servos2 Chain (niente I2C)
    bool     restartNeeded = false;  // il nuovo controller cambia l'uso della Port A: serve un riavvio
    ServoStatus servo[NUM_CH] = {};  // per canale (i canali non usati restano a 0)
    float    currentA     = 0;
    bool     currentValid = false;

    // IMU (solo se abilitata nelle impostazioni)
    bool     imuOk     = false;  // collegata e inizializzata
    bool     imuActive = false;  // sta comandando i servo in questo momento
    uint32_t imuErrors = 0;
    float    imuPitch  = 0;      // inclinazione avanti/indietro (gradi, filtrata)
    float    imuRoll   = 0;      // inclinazione laterale (gradi, filtrata)

    // cambio indirizzo joystick 2: seq aumenta a ogni tentativo concluso
    uint8_t    addrSeq    = 0;
    AddrResult addrResult = AddrResult::None;
};

namespace Arm {
void begin();                          // avvia I2C, periferiche e task di controllo
void getSnapshot(ArmSnapshot& out);    // copia thread-safe dello stato

// Comandi (thread-safe, eseguiti dal task di controllo)
void requestNextMode();
void requestHome();
void requestTogglePause();
void requestRecalibrate(int joy);       // joy = 0 / 1
void requestSetJoy2Address();          // 0x63 -> 0x64 (collegare SOLO il joystick da cambiare)
void requestImuZero();                 // la posizione attuale dell'IMU diventa lo "zero"

// Menu impostazioni aperto: le leve e l'IMU non muovono i servo (HOME funziona).
void setMenuActive(bool active);
// Anteprima dal menu: il servo 180° sul canale ch va lentamente a deg (ch = -1: spenta).
void setPreview(int ch, int deg);

// Joystick a video: quando attivi, i due stick sul touchscreen sostituiscono le leve fisiche.
// x, y = -1..+1 (X+ = destra, Y+ = su). Se la UI non aggiorna la posizione per piu' di
// VIRTUAL_JOY_TIMEOUT_MS, lo stick viene considerato al centro (sicurezza).
void setVirtualJoy(bool active);
void setVirtualStick(int joy, float x, float y);

// true se all'avvio la Port A e' stata impostata come seriale per la 8Servos2 Chain
// (Joystick2 e IMU Unit I2C non sono utilizzabili). Cambiare questo richiede un riavvio.
bool portAIsChain();

const char* dirName(JoyDir d);
}  // namespace Arm
