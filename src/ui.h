// Interfaccia grafica sul display 320x240 della CoreS3 SE.
//  - sinistra : direzione del joystick (cerchio, settore attivo, testo)
//  - destra   : stato dei 5 servo (posizione / velocita')
//  - in basso : tasti touch MODO / HOME / STOP
#pragma once

namespace Ui {
void showSplash(const char* line1, const char* line2);
void begin();
void update();  // da chiamare in loop() dopo M5.update()
}  // namespace Ui
