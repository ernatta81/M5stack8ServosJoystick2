#include "unit_8servos.h"

#include <M5Chain.h>
#include <math.h>
#include <string.h>

namespace {
constexpr uint8_t REG_MODE        = 0x00;
constexpr uint8_t REG_SERVO_ANGLE = 0x50;
constexpr uint8_t REG_SERVO_PULSE = 0x60;  // solo 8Servos
constexpr uint8_t REG_CURRENT_V1  = 0xA0;  // 8Servos: float in A
constexpr uint8_t REG_CURRENT_V2  = 0xF6;  // 8Servos2: uint16 in mA
constexpr uint8_t REG_FW_VER      = 0xFE;

// 8Servos2: angolo 0..180 = 500..2500 us
constexpr float V2_US_MIN = 500.f;
constexpr float V2_US_MAX = 2500.f;

// Chain: timeout brevi, il task di controllo non deve restare fermo a lungo
constexpr unsigned long CHAIN_TIMEOUT_MS = 30;
constexpr unsigned long CHAIN_BAUD       = 115200;
constexpr uint8_t       CHAIN_OP_SUCCESS = 0x01;  // esito "operazione riuscita" del firmware Chain

Chain g_chain;

// Scrittura registro che chiude SEMPRE la transazione, anche in caso di errore
// (altrimenti il bus I2C resterebbe bloccato).
bool writeReg(m5::I2C_Class* bus, uint8_t addr, uint8_t reg, const uint8_t* data, size_t len,
              uint32_t freq) {
    if (!bus || !bus->start(addr, false, freq)) return false;
    bool ok = bus->write(reg) && bus->write(data, len);
    ok      = bus->stop() && ok;
    return ok;
}

uint8_t usToAngle(uint16_t us) {
    float a = (us - V2_US_MIN) * 180.f / (V2_US_MAX - V2_US_MIN);
    if (a < 0) a = 0;
    if (a > 180) a = 180;
    return (uint8_t)lroundf(a);
}
}  // namespace

const char* Unit8Servos::modelName(uint8_t model) {
    switch (model) {
        case MODEL_8SERVOS2:       return "8Servos2";
        case MODEL_8SERVOS2_CHAIN: return "8Servos2 Chain";
        default:                   return "8Servos";
    }
}

void Unit8Servos::setChainPins(int rxPin, int txPin) {
    if (_chainStarted) {
        Serial2.end();
        _chainStarted = false;
    }
    _chainRx = rxPin;
    _chainTx = txPin;
}

// Avvia la seriale della catena (solo se serve; di nuovo dopo uno scambio RX/TX)
bool Unit8Servos::chainBegin() {
    if (_chainStarted) return true;
    if (_chainRx < 0 || _chainTx < 0) return false;
    const int rx = _chainSwap ? _chainTx : _chainRx;
    const int tx = _chainSwap ? _chainRx : _chainTx;
    g_chain.begin(&Serial2, CHAIN_BAUD, rx, tx);
    _chainStarted = true;
    return true;
}

void Unit8Servos::begin(m5::I2C_Class* bus, uint8_t addr, uint32_t freq, Model model) {
    _bus   = bus;
    _addr  = addr;
    _freq  = freq;
    _model = model;
}

void Unit8Servos::setTarget(Model model, uint8_t addr) {
    _model      = model;
    _addr       = addr;
    _angleDirty = true;  // Chain: alla prossima occasione reinvia tutti gli angoli
}

bool Unit8Servos::probe() {
    if (isChain()) {
        // la catena risponde? quante unit ci sono? quella alla posizione _addr e' una 8Servos2 Chain?
        if (!chainBegin()) return false;
        if (!g_chain.isDeviceConnected(1, CHAIN_TIMEOUT_MS)) {
            // nessuna risposta: al prossimo tentativo prova con RX e TX scambiati
            Serial2.end();
            _chainStarted = false;
            _chainSwap    = !_chainSwap;
            return false;
        }
        uint16_t n = 0;
        if (g_chain.getDeviceNum(&n, 60) != CHAIN_OK || n == 0 || _addr == 0 || _addr > n) return false;
        chain_device_type_t type = CHAIN_UNKNOWN_TYPE_CODE;
        if (g_chain.getDeviceType(_addr, &type, CHAIN_TIMEOUT_MS) != CHAIN_OK) return false;
        return type == UNIT_8SERVOS2_CHAIN_TYPE_CODE;
    }
    return _bus && _bus->scanID(_addr, _freq);
}

bool Unit8Servos::setChannelMode(uint8_t ch, Mode mode) const {
    if (ch > 7) return false;
    if (isChain()) {
        uint8_t op = 0;
        return g_chain.setServosMode(_addr, ch, (user_gpio_mode_t)mode, &op, CHAIN_TIMEOUT_MS) == CHAIN_OK &&
               op == CHAIN_OP_SUCCESS;
    }
    if (!_bus) return false;
    const uint8_t m = mode;
    return writeReg(_bus, _addr, REG_MODE + ch, &m, 1, _freq);
}

uint16_t Unit8Servos::quantize(uint16_t us) const {
    if (_model == MODEL_8SERVOS) return us;
    return (uint16_t)lroundf(V2_US_MIN + usToAngle(us) * (V2_US_MAX - V2_US_MIN) / 180.f);
}

bool Unit8Servos::setPulse(uint8_t ch, uint16_t us) {
    if (ch > 7) return false;
    if (isChain()) {
        const uint8_t a = usToAngle(us);
        if (_angle[ch] != a) {
            _angle[ch]  = a;
            _angleDirty = true;
        }
        return true;
    }
    if (!_bus) return false;
    if (_model == MODEL_8SERVOS2) {
        const uint8_t angle = usToAngle(us);
        return writeReg(_bus, _addr, REG_SERVO_ANGLE + ch, &angle, 1, _freq);
    }
    const uint8_t buf[2] = {(uint8_t)(us & 0xFF), (uint8_t)(us >> 8)};
    return writeReg(_bus, _addr, REG_SERVO_PULSE + ch * 2, buf, sizeof(buf), _freq);
}

bool Unit8Servos::flush(bool force) {
    if (!isChain() || (!_angleDirty && !force)) return true;
    uint8_t op = 0;
    if (g_chain.setServosAngleAll(_addr, _angle, sizeof(_angle), &op, CHAIN_TIMEOUT_MS) != CHAIN_OK ||
        op != CHAIN_OP_SUCCESS)
        return false;  // resta da inviare: riprova al prossimo ciclo
    _angleDirty = false;
    return true;
}

bool Unit8Servos::readCurrent(float& amps) const {
    if (isChain()) {
        uint16_t ma = 0;
        if (g_chain.getServosSysCurrent(_addr, &ma, CHAIN_TIMEOUT_MS) != CHAIN_OK) return false;
        amps = ma / 1000.f;
        return true;
    }
    if (!_bus) return false;
    if (_model == MODEL_8SERVOS2) {
        uint8_t b[2];
        if (!_bus->readRegister(_addr, REG_CURRENT_V2, b, sizeof(b), _freq)) return false;
        amps = (uint16_t)(b[0] | (b[1] << 8)) / 1000.f;
        return true;
    }
    uint8_t buf[4];
    if (!_bus->readRegister(_addr, REG_CURRENT_V1, buf, sizeof(buf), _freq)) return false;
    memcpy(&amps, buf, sizeof(amps));
    return true;
}

bool Unit8Servos::readFirmwareVersion(uint8_t& version) const {
    if (isChain()) return g_chain.getFirmwareVersion(_addr, &version, CHAIN_TIMEOUT_MS) == CHAIN_OK;
    return _bus && _bus->readRegister(_addr, REG_FW_VER, &version, 1, _freq);
}
