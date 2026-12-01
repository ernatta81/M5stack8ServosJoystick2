// Controller del braccio robotico.
// Gira in un task FreeRTOS dedicato (50 Hz): legge il joystick, muove i servo
// e pubblica uno "snapshot" dello stato che la UI disegna sul display.
#pragma once

#include <stdint.h>

#include "config.h"

enum class JoyDir : uint8_t { Center, N, NE, E, SE, S, SW, W, NW };

struct ServoStatus {
    float    value;  // 180°: angolo in gradi | 360°: velocita' -1..+1
    uint16_t pulse;  // impulso inviato in us
};

struct ArmSnapshot {
    // collegamenti
    bool     joyOk          = false;
    bool     servoOk        = false;
    uint8_t  joyFw          = 0;
    uint8_t  servoFw        = 0;
    uint32_t joyErrors      = 0;
    uint32_t servoErrors    = 0;
    uint8_t  i2cFound[16]   = {};  // indirizzi trovati sulla Port A (diagnostica)
    uint8_t  i2cFoundCount  = 0;
    uint32_t loopCount      = 0;   // cicli del task di controllo (diagnostica: deve aumentare)

    // joystick
    bool     calibrated = false;
    uint16_t rawX = 0, rawY = 0;
    uint16_t centerX = 32768, centerY = 32768;
    float    x = 0, y = 0;      // posizione normalizzata -1..+1 (X+ = destra, Y+ = su)
    float    magnitude = 0;     // 0..1
    float    angleDeg = 0;      // 0 = destra, 90 = su
    JoyDir   dir = JoyDir::Center;
    bool     button = false;

    // stato braccio
    uint8_t  mode    = 0;
    bool     paused  = false;
    bool     homing  = false;
    ServoStatus servo[NUM_SERVOS] = {};
    float    currentA     = 0;
    bool     currentValid = false;
};

namespace Arm {
void begin();                          // avvia I2C, periferiche e task di controllo
void getSnapshot(ArmSnapshot& out);    // copia thread-safe dello stato

// Comandi (thread-safe, eseguiti dal task di controllo)
void requestNextMode();
void requestHome();
void requestTogglePause();
void requestRecalibrate();

const char* dirName(JoyDir d);
}  // namespace Arm
