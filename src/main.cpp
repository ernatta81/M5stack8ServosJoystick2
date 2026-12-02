// =============================================================================
//  Braccio robotico con M5Stack CoreS3 SE + Unit 8Servos + Joystick2 Unit
// -----------------------------------------------------------------------------
//  Comandi:
//    Joystick SX/DX/SU/GIU ...... muove i servo assegnati alla modalita' attiva
//    Click pulsante joystick .... modalita' successiva
//    Pressione lunga (1 s) ...... HOME (servo 180° in posizione di riposo)
//    Tasto touch MODO > ......... modalita' successiva
//    Tasto touch HOME ........... HOME
//    Tasto touch STOP ........... pausa / riprendi (blocca tutti i servo)
//    Tenere premuto sul cerchio . ricalibra il centro del joystick
//
//  Tutta la configurazione (canali, limiti, velocita', modalita') e' in
//  include/config.h
// =============================================================================
#include <M5Unified.h>

#include "arm.h"
#include "serial_log.h"
#include "ui.h"

void setup() {
    auto cfg            = M5.config();
    cfg.serial_baudrate = 115200;
    M5.begin(cfg);
    // NB: non impostare Serial.setTxTimeoutMs(0): con questo core (Arduino-ESP32 2.0.17)
    // lo 0 diventa un'attesa infinita quando il PC non legge la porta. Tutte le stampe
    // passano da logPrintf(), che non blocca mai.
    M5.Display.setBrightness(160);

    logPrintf("\n=== Braccio robotico: CoreS3 SE + 8Servos + Joystick2 ===\n");

    Ui::showSplash("Avvio in corso...", "Non toccare il joystick");
    delay(300);

    Arm::begin();  // I2C Port A, calibrazione joystick, servo in HOME, task di controllo
    Ui::begin();
}

void loop() {
    M5.update();  // touch
    Ui::update();
    delay(5);
}
