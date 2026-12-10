// Impostazioni modificabili dal menu a schermo.
// Vengono salvate nella memoria interna (NVS) della CoreS3; al primo avvio, o se
// i dati salvati non sono validi, si usano i valori di fabbrica di config.h.
//
// Thread-safe: il task di controllo e l'interfaccia ne leggono una copia con get().
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

struct ServoSettings {
    uint8_t  kind;        // ServoKind
    uint8_t  invert;      // 0/1
    uint8_t  autoHome;    // 0/1 (solo 180°)
    uint8_t  minDeg;      // 180°
    uint8_t  maxDeg;
    uint8_t  homeDeg;
    uint16_t speedDegS;
    uint16_t pulseMinUs;  // 180°: impulso a 0° (solo da config.h)
    uint16_t pulseMaxUs;  // 180°: impulso a 180°
    uint16_t stopUs;      // 360°
    uint16_t spanUs;      // 360°
};

struct JoySettings {
    uint8_t invertX;
    uint8_t invertY;
    uint8_t swapXY;
};

struct ImuSettings {
    uint8_t enabled;
    int8_t  pitchCh;      // avanti/indietro -> canale (-1 = nessuno)
    int8_t  rollCh;       // laterale -> canale (-1 = nessuno)
    uint8_t sensX10;      // 5..30 (= 0.5 .. 3.0 gradi servo per grado)
    uint8_t filter;       // 1..10
    uint8_t invertPitch;
    uint8_t invertRoll;
};

struct SettingsData {
    ServoSettings servo[NUM_CH];
    JoySettings   joy[NUM_JOY];
    uint8_t       deadzonePct;   // 0..30
    uint8_t       expoPct;       // 0..100
    uint16_t      homeSpeedDegS; // 10..180
    int8_t        axis[NUM_MODES][NUM_JOY][2];  // canale per asse (-1 = nessuno)
    ImuSettings   imu;
    uint8_t       reserved;      // allinea la struttura (nessun byte di riempimento nascosto)
};
static_assert(offsetof(SettingsData, reserved) + 1 == sizeof(SettingsData),
              "SettingsData: byte di riempimento nascosti, controlla l'allineamento dei campi");

namespace Settings {
void begin();                         // carica dalla memoria interna (o valori di fabbrica)
void get(SettingsData& out);          // copia attuale
void set(const SettingsData& in);     // applica subito (NON salva)
uint32_t revision();                  // aumenta a ogni set(): il task di controllo lo confronta
bool dirty();                         // ci sono modifiche non salvate
bool save();                          // salva nella memoria interna
void revert();                        // torna all'ultima versione salvata
void factory(SettingsData& out);      // valori di fabbrica (config.h)
bool loadedFromFlash();               // false = in uso i valori di fabbrica

// regole di coerenza applicate a ogni set() (limiti, assi su canali usati...)
void sanitize(SettingsData& d);

const char* channelName(int ch);      // nome del canale (da config.h)
}  // namespace Settings
