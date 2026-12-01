// Driver minimale per M5Stack Unit 8Servos (STM32F030, I2C 0x25)
// Mappa registri (da libreria ufficiale M5Unit-8Servo):
//   0x00..0x07  modalita' canale (3 = controllo servo)
//   0x50..0x57  angolo servo 8 bit (0..180)
//   0x60..0x6F  impulso servo 16 bit little-endian in us (500..2500)
//   0xA0        corrente assorbita (float 4 byte, Ampere)
//   0xFE        versione firmware
#pragma once

#include <M5Unified.h>

class Unit8Servos {
public:
    enum Mode : uint8_t {
        DIGITAL_INPUT  = 0,
        DIGITAL_OUTPUT = 1,
        ADC_INPUT      = 2,
        SERVO_CTL      = 3,
        RGB_LED        = 4,
        PWM_OUT        = 5,
    };

    void begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq);

    bool probe() const;
    bool setChannelMode(uint8_t ch, Mode mode) const;
    bool setPulse(uint8_t ch, uint16_t us) const;
    bool setAngle(uint8_t ch, uint8_t deg) const;
    bool readCurrent(float& amps) const;
    bool readFirmwareVersion(uint8_t& version) const;

private:
    m5::I2C_Class* _bus  = nullptr;
    uint8_t        _addr = 0x25;
    uint32_t       _freq = 100000;
};
