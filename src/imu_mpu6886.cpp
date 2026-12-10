#include "imu_mpu6886.h"

namespace {
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_ACCEL_CFG2   = 0x1D;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;
constexpr uint8_t WHO_AM_I_VALUE   = 0x19;
constexpr float   LSB_PER_G        = 16384.f;  // fondo scala +-2 g
}  // namespace

void ImuMpu6886::begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq) {
    _bus  = bus;
    _addr = addr;
    _freq = freq;
}

bool ImuMpu6886::writeReg(uint8_t reg, uint8_t val) const {
    if (!_bus || !_bus->start(_addr, false, _freq)) return false;
    bool ok = _bus->write(reg) && _bus->write(val);
    ok      = _bus->stop() && ok;  // chiude SEMPRE la transazione
    return ok;
}

bool ImuMpu6886::probe() const {
    if (!_bus || !_bus->scanID(_addr, _freq)) return false;
    uint8_t who = 0;
    return _bus->readRegister(_addr, REG_WHO_AM_I, &who, 1, _freq) && who == WHO_AM_I_VALUE;
}

bool ImuMpu6886::init() const {
    if (!writeReg(REG_PWR_MGMT_1, 0x00)) return false;  // sveglia
    delay(10);
    if (!writeReg(REG_PWR_MGMT_1, 0x80)) return false;  // reset
    delay(10);
    if (!writeReg(REG_PWR_MGMT_1, 0x01)) return false;  // clock automatico
    delay(10);
    return writeReg(REG_ACCEL_CONFIG, 0x00) &&  // +-2 g
           writeReg(REG_ACCEL_CFG2, 0x04) &&    // filtro passa-basso ~21 Hz
           writeReg(REG_CONFIG, 0x01) &&
           writeReg(REG_SMPLRT_DIV, 0x05);
}

bool ImuMpu6886::readAccel(float& ax, float& ay, float& az) const {
    uint8_t b[6];
    if (!_bus || !_bus->readRegister(_addr, REG_ACCEL_XOUT_H, b, sizeof(b), _freq)) return false;
    ax = (int16_t)((b[0] << 8) | b[1]) / LSB_PER_G;
    ay = (int16_t)((b[2] << 8) | b[3]) / LSB_PER_G;
    az = (int16_t)((b[4] << 8) | b[5]) / LSB_PER_G;
    return true;
}
