// Driver minimale per M5Stack Joystick2 Unit (STM32G030, I2C 0x63 di fabbrica)
// Mappa registri (da libreria ufficiale M5Unit-Joystick2):
//   0x00  X,Y ADC grezzo 16 bit little-endian (0..65535)
//   0x20  pulsante (0 = premuto, 1 = rilasciato)
//   0x30  LED RGB (byte: B, G, R)
//   0xFE  versione firmware
//   0xFF  indirizzo I2C (scrittura di 1 byte: il firmware lo salva nella sua
//         flash e lo applica subito, vedi M5Unit-Joystick2-Internal-FW)
//
// Le letture usano due transazioni separate (indirizzo registro + STOP, breve
// pausa, poi lettura), come il driver ufficiale UIFlow2: il firmware STM32 del
// joystick ha bisogno di quella pausa per preparare i dati.
#pragma once

#include <M5Unified.h>

class Joystick2 {
public:
    void begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq);

    bool probe() const;
    bool readRaw(uint16_t& x, uint16_t& y) const;
    bool readButton(bool& pressed) const;
    bool setLed(uint32_t rgb) const;
    bool readFirmwareVersion(uint8_t& version) const;
    // Cambia (in modo permanente) l'indirizzo I2C del joystick che risponde a
    // quello attuale. ATTENZIONE: cambia TUTTI i joystick con lo stesso indirizzo.
    bool writeI2cAddress(uint8_t newAddr) const;
    uint8_t address() const { return _addr; }

private:
    bool readReg(uint8_t reg, uint8_t* buf, size_t len) const;
    bool writeReg(uint8_t reg, const uint8_t* data, size_t len) const;
    void waitGap() const;

    m5::I2C_Class*   _bus  = nullptr;
    uint8_t          _addr = 0x63;
    uint32_t         _freq = 100000;
    mutable uint32_t _lastUs = 0;  // fine dell'ultima transazione
};
