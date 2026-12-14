// Driver minimale per le unit servo M5Stack a 8 canali (I2C, 0x25 di fabbrica):
//
//  Unit 8Servos  (STM32F030, U165)            Unit 8Servos2 (STM32G031, U222)
//  0x00..0x07  modalita' canale (3 = servo)   uguale
//  0x50..0x57  angolo 0..180                   angolo 0..180 (0,5..2,5 ms, PWM hardware)
//  0x60..0x6F  impulso in us (16 bit LE)       -- (0x60 = configurazione LED RGB!)
//  0xA0        corrente, float in A            --
//  0xF6        --                              corrente, uint16 in mA
//  0xFE        versione firmware               uguale
//  indirizzo   fisso 0x25                      0x25..0x34 con il selettore rotativo
//
// La 8Servos2 accetta solo gradi interi: il driver converte l'impulso richiesto
// nell'angolo piu' vicino (passi di circa 11 us).
//
// Unit 8Servos2 Chain (STM32G031, U223): stessa unit ma con seriale UART a catena
// (protocollo M5Stack Chain, 115200 baud, libreria M5Chain) invece dell'I2C.
// Va collegata alla Port C (UART) e non alla Port A. Al posto dell'indirizzo c'e' la
// posizione nella catena (1 = prima unit collegata alla scheda). Gli angoli dei servo
// vengono raccolti e inviati tutti insieme con flush(): un solo pacchetto per ciclo.
//
// Fonti: librerie M5Unit-8Servo, M5Unit-8Servos2-I2C e M5Chain; firmware
// M5Unit-8Servos2-I2C-Internal-FW e M5Chain-Series-Internal-FW (Unit-8Servos-Chain).
#pragma once

#include <M5Unified.h>

class Unit8Servos {
public:
    enum Model : uint8_t {
        MODEL_8SERVOS  = 0,  // STM32F030
        MODEL_8SERVOS2 = 1,  // STM32G031, I2C
        MODEL_8SERVOS2_CHAIN = 2,  // STM32G031, UART Chain
        MODEL_COUNT
    };

    enum Mode : uint8_t {
        DIGITAL_INPUT  = 0,
        DIGITAL_OUTPUT = 1,
        ADC_INPUT      = 2,
        SERVO_CTL      = 3,
        RGB_LED        = 4,
        PWM_OUT        = 5,
    };

    void begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq, Model model);
    // pin della seriale per il modello Chain (da chiamare prima di begin)
    void setChainPins(int rxPin, int txPin);
    void setTarget(Model model, uint8_t addr);  // cambia modello / indirizzo (Chain: posizione)
    Model   model() const { return _model; }
    uint8_t address() const { return _addr; }

    // Chain: se la unit non risponde, al tentativo successivo RX e TX vengono scambiati
    // (cosi' funziona qualunque sia il verso dei fili sul connettore)
    bool probe();
    bool setChannelMode(uint8_t ch, Mode mode) const;
    // impulso in us; con la 8Servos2 viene inviato come angolo (vedi quantize).
    // Chain: l'angolo viene solo memorizzato, lo invia flush().
    bool setPulse(uint8_t ch, uint16_t us);
    // Chain: invia in un solo pacchetto gli angoli cambiati (no-op per i modelli I2C).
    // force = invia comunque tutti gli angoli (dopo una riconnessione).
    bool flush(bool force = false);
    bool isChain() const { return _model == MODEL_8SERVOS2_CHAIN; }
    int  chainRxPin() const { return _chainRx; }
    int  chainTxPin() const { return _chainTx; }
    bool chainSwapped() const { return _chainSwap; }
    // impulso che la unit generera' davvero (8Servos2: arrotondato all'angolo intero)
    uint16_t quantize(uint16_t us) const;
    bool readCurrent(float& amps) const;
    bool readFirmwareVersion(uint8_t& version) const;

    static const char* modelName(uint8_t model);

private:
    bool chainBegin();
    int     _chainRx = -1, _chainTx = -1;
    bool    _chainStarted  = false;
    bool    _chainSwap     = false;  // RX e TX scambiati
    uint8_t _angle[8]      = {90, 90, 90, 90, 90, 90, 90, 90};  // Chain: angoli da inviare
    bool    _angleDirty    = false;

    m5::I2C_Class* _bus   = nullptr;
    uint8_t        _addr  = 0x25;
    uint32_t       _freq  = 100000;
    Model          _model = MODEL_8SERVOS;
};
