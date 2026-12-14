// Interfaccia grafica sul display 320x240 della CoreS3 SE.
//  - sinistra : direzione dei due joystick (cerchi, settore attivo, testo)
//  - destra   : stato dei servo attivi (posizione / velocita')
//  - in basso : tasti touch MODO / HOME / STOP / MENU
//  - MENU     : impostazioni (vedi menu.h)
#pragma once

#include <stdint.h>

namespace Ui {
void showSplash(const char* line1, const char* line2);
void begin();
void update();  // da chiamare in loop() dopo M5.update()
void toast(const char* msg, uint32_t ms = 1500);  // breve messaggio in sovrimpressione
void scheduleRestart(uint32_t ms);                // riavvia la scheda tra ms millisecondi
}  // namespace Ui
