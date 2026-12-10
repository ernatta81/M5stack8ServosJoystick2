// Driver minimale per la IMU Unit M5Stack (MPU6886, I2C 0x68).
// Usa solo l'accelerometro: da fermo misura la direzione della gravita', cioe'
// l'inclinazione avanti/indietro (pitch) e laterale (roll). La rotazione attorno
// all'asse verticale NON si puo' misurare in modo stabile senza bussola.
//
// Registri (datasheet MPU6886 / libreria M5Stack):
//   0x6B PWR_MGMT_1, 0x1C ACCEL_CONFIG, 0x1D ACCEL_CONFIG2, 0x19 SMPLRT_DIV,
//   0x1A CONFIG, 0x3B..0x40 accelerazione X,Y,Z (int16 big-endian), 0x75 WHO_AM_I (= 0x19)
#pragma once

#include <M5Unified.h>

class ImuMpu6886 {
public:
    void begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq);
    bool probe() const;   // risponde ed e' un MPU6886
    bool init() const;    // configura l'accelerometro (+-2 g)
    bool readAccel(float& ax, float& ay, float& az) const;  // in g

private:
    bool writeReg(uint8_t reg, uint8_t val) const;

    m5::I2C_Class* _bus  = nullptr;
    uint8_t        _addr = 0x68;
    uint32_t       _freq = 100000;
};
