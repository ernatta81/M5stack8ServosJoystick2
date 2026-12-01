#include "unit_8servos.h"

#include <string.h>

namespace {
constexpr uint8_t REG_MODE        = 0x00;
constexpr uint8_t REG_SERVO_ANGLE = 0x50;
constexpr uint8_t REG_SERVO_PULSE = 0x60;
constexpr uint8_t REG_CURRENT     = 0xA0;
constexpr uint8_t REG_FW_VER      = 0xFE;

// Scrittura registro che chiude SEMPRE la transazione, anche in caso di errore
// (altrimenti il bus I2C resterebbe bloccato).
bool writeReg(m5::I2C_Class* bus, uint8_t addr, uint8_t reg, const uint8_t* data, size_t len,
              uint32_t freq) {
    if (!bus || !bus->start(addr, false, freq)) return false;
    bool ok = bus->write(reg) && bus->write(data, len);
    ok      = bus->stop() && ok;
    return ok;
}
}  // namespace

void Unit8Servos::begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq) {
    _bus  = bus;
    _addr = addr;
    _freq = freq;
}

bool Unit8Servos::probe() const {
    return _bus && _bus->scanID(_addr, _freq);
}

bool Unit8Servos::setChannelMode(uint8_t ch, Mode mode) const {
    if (!_bus || ch > 7) return false;
    const uint8_t m = mode;
    return writeReg(_bus, _addr, REG_MODE + ch, &m, 1, _freq);
}

bool Unit8Servos::setPulse(uint8_t ch, uint16_t us) const {
    if (!_bus || ch > 7) return false;
    const uint8_t buf[2] = {(uint8_t)(us & 0xFF), (uint8_t)(us >> 8)};
    return writeReg(_bus, _addr, REG_SERVO_PULSE + ch * 2, buf, sizeof(buf), _freq);
}

bool Unit8Servos::setAngle(uint8_t ch, uint8_t deg) const {
    if (!_bus || ch > 7) return false;
    if (deg > 180) deg = 180;
    return writeReg(_bus, _addr, REG_SERVO_ANGLE + ch, &deg, 1, _freq);
}

bool Unit8Servos::readCurrent(float& amps) const {
    uint8_t buf[4];
    if (!_bus || !_bus->readRegister(_addr, REG_CURRENT, buf, sizeof(buf), _freq)) return false;
    memcpy(&amps, buf, sizeof(amps));
    return true;
}

bool Unit8Servos::readFirmwareVersion(uint8_t& version) const {
    return _bus && _bus->readRegister(_addr, REG_FW_VER, &version, 1, _freq);
}
