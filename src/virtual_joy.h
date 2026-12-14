// Joystick a video: due stick sul touchscreen che sostituiscono i Joystick2 fisici
// (utile quando non sono collegati). Si apre da MENU > JOY > JOYSTICK A VIDEO.
//  - trascina il dito su un cerchio per muovere lo stick; rilasciato torna al centro
//  - si possono usare entrambi gli stick insieme (due dita)
//  - in basso: MODO / HOME / STOP / ESCI
// Mentre la schermata e' aperta le leve fisiche vengono ignorate.
#pragma once

#include <M5Unified.h>

#include "arm.h"
#include "settings.h"

namespace VirtualJoy {
void open();
void close();
bool isOpen();
void handleTouch();  // da chiamare a ogni giro di loop() (legge fino a 2 dita)
void draw(LovyanGFX& c, const ArmSnapshot& snap, const SettingsData& set);
}  // namespace VirtualJoy
