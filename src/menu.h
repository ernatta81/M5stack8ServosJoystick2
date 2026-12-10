// Menu impostazioni a schermo (tasto MENU).
// Pagine: SERVO (per canale), JOY, ASSI, IMU, SISTEMA.
// Le modifiche valgono subito; all'uscita (ESCI) vengono salvate nella memoria
// interna della CoreS3. Con il menu aperto le leve e l'IMU non muovono i servo.
#pragma once

#include <M5Unified.h>

#include "arm.h"

namespace Menu {
void open();
bool isOpen();
void handleTouch(const m5::Touch_Class::touch_detail_t& t);
void draw(LovyanGFX& c, const ArmSnapshot& snap);
}  // namespace Menu
