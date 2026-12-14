// =============================================================================
//  Braccio robotico con M5Stack CoreS3 SE / Core2 + Unit 8Servos(2) + Joystick2 Unit
// -----------------------------------------------------------------------------
//  Comandi:
//    Leve dei due joystick ....... muovono i servo assegnati alla modalita' attiva
//    Click pulsante joystick ..... modalita' successiva
//    Pressione lunga (1 s) ....... HOME (servo 180° in posizione di riposo)
//    Tasti touch ................. MODO > / HOME / STOP / MENU
//    Tenere premuto un cerchio ... ricalibra il centro di quel joystick
//
//  Le impostazioni si cambiano dal MENU a schermo e restano salvate nella
//  memoria interna; i valori di fabbrica sono in include/config.h
// =============================================================================
#include <M5Unified.h>

#include "arm.h"
#include "serial_log.h"
#include "settings.h"
#include "ui.h"

void setup() {
    auto cfg            = M5.config();
    cfg.serial_baudrate = 115200;
    M5.begin(cfg);
    // NB: non impostare Serial.setTxTimeoutMs(0): con questo core (Arduino-ESP32 2.0.17)
    // lo 0 diventa un'attesa infinita quando il PC non legge la porta. Tutte le stampe
    // passano da logPrintf(), che non blocca mai.
    M5.Display.setBrightness(160);

    logPrintf("\n=== Braccio robotico (scheda M5 tipo %d) ===\n", (int)M5.getBoard());

    Ui::showSplash("Avvio in corso...", "Non toccare il joystick");
    delay(300);

    Settings::begin();  // impostazioni salvate (o valori di fabbrica)
    Arm::begin();       // I2C Port A, calibrazione joystick, servo in HOME, task di controllo
    Ui::begin();
}

void loop() {
    M5.update();  // touch
    Ui::update();
    delay(5);
}
