#include "joystick2.h"

#include "config.h"

namespace {
constexpr uint8_t REG_ADC_16BIT = 0x00;
constexpr uint8_t REG_BUTTON    = 0x20;
constexpr uint8_t REG_RGB       = 0x30;
constexpr uint8_t REG_FW_VER    = 0xFE;
constexpr uint8_t REG_I2C_ADDR  = 0xFF;
}  // namespace

void Joystick2::begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq) {
    _bus    = bus;
    _addr   = addr;
    _freq   = freq;
    _lastUs = micros();
}

// Garantisce una pausa minima tra due transazioni verso il joystick.
void Joystick2::waitGap() const {
    const uint32_t elapsed = micros() - _lastUs;
    if (elapsed < JOY_I2C_GAP_US) delayMicroseconds(JOY_I2C_GAP_US - elapsed);
}

bool Joystick2::readReg(uint8_t reg, uint8_t* buf, size_t len) const {
    if (!_bus) return false;

    // 1) invia il numero di registro e chiude con STOP
    waitGap();
    if (!_bus->start(_addr, false, _freq)) return false;
    bool ok = _bus->write(reg);
    ok      = _bus->stop() && ok;  // la transazione va SEMPRE chiusa
    _lastUs = micros();
    if (!ok) return false;

    // 2) dopo una pausa legge i dati in una transazione separata
    waitGap();
    if (!_bus->start(_addr, true, _freq)) return false;
    ok      = _bus->read(buf, len, true);
    ok      = _bus->stop() && ok;
    _lastUs = micros();
    return ok;
}

bool Joystick2::writeReg(uint8_t reg, const uint8_t* data, size_t len) const {
    if (!_bus) return false;
    waitGap();
    if (!_bus->start(_addr, false, _freq)) return false;
    bool ok = _bus->write(reg) && _bus->write(data, len);
    ok      = _bus->stop() && ok;
    _lastUs = micros();
    return ok;
}

bool Joystick2::probe() const {
    if (!_bus) return false;
    waitGap();
    const bool ok = _bus->scanID(_addr, _freq);
    _lastUs       = micros();
    return ok;
}

bool Joystick2::readRaw(uint16_t& x, uint16_t& y) const {
    uint8_t buf[4];
    if (!readReg(REG_ADC_16BIT, buf, sizeof(buf))) return false;
    x = (uint16_t)(buf[0] | (buf[1] << 8));
    y = (uint16_t)(buf[2] | (buf[3] << 8));
    return true;
}

bool Joystick2::readButton(bool& pressed) const {
    uint8_t v;
    if (!readReg(REG_BUTTON, &v, 1)) return false;
    pressed = (v == 0);
    return true;
}

bool Joystick2::setLed(uint32_t rgb) const {
    // Stesso formato della libreria ufficiale: uint32 little-endian -> B, G, R, 0
    const uint8_t buf[4] = {(uint8_t)(rgb & 0xFF), (uint8_t)((rgb >> 8) & 0xFF),
                            (uint8_t)((rgb >> 16) & 0xFF), 0};
    return writeReg(REG_RGB, buf, sizeof(buf));
}

bool Joystick2::readFirmwareVersion(uint8_t& version) const {
    return readReg(REG_FW_VER, &version, 1);
}

bool Joystick2::writeI2cAddress(uint8_t newAddr) const {
    if (newAddr < 0x08 || newAddr > 0x77) return false;
    // il firmware accetta il comando solo se arrivano esattamente 2 byte: 0xFF, indirizzo
    return writeReg(REG_I2C_ADDR, &newAddr, 1);
}
