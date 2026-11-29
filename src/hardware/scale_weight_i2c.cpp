// Scale ADC on the Tab5: an M5 Weight I2C unit, an HX711 behind an STM32 that
// answers on I2C. The same interface as scale.cpp (NAU7802).
//
// Only the raw ADC register is used. The unit can also tare and scale by
// itself, but the firmware already does both, with its own calibration stored
// in NVS, so the unit stays a plain ADC and every board calibrates the same
// way. Register map from M5's MIT-licensed M5Unit-WeightI2C driver.
#if defined(BOARD_TAB5)

#include "scale.h"

#include "app_config.h"

namespace {

constexpr uint8_t REG_RAW_ADC   = 0x00;   // int32, little endian
constexpr uint8_t REG_FILTER_LP = 0x80;   // low-pass filter on/off
constexpr uint8_t REG_FILTER_AVG = 0x81;  // samples averaged
constexpr uint8_t REG_FILTER_EMA = 0x82;  // EMA weight
constexpr uint8_t REG_FIRMWARE  = 0xFE;

// The HX711 behind the unit converts at 10 samples per second. Reading more
// often returns the same sample again, which the moving average in
// scale_state.cpp would then count twice, so a new one is only reported once
// this has passed since the last.
constexpr uint32_t SAMPLE_PERIOD_MS = 100;

TwoWire* wire = nullptr;
uint32_t last_read_ms = 0;

bool writeReg8(uint8_t reg, uint8_t value) {
  wire->beginTransmission(I2C_ADDR_NAU7802);
  wire->write(reg);
  wire->write(value);
  return wire->endTransmission() == 0;
}

bool readRegs(uint8_t reg, uint8_t* out, uint8_t len) {
  wire->beginTransmission(I2C_ADDR_NAU7802);
  wire->write(reg);
  if (wire->endTransmission(false) != 0) return false;
  if (wire->requestFrom((uint8_t)I2C_ADDR_NAU7802, len) != len) return false;
  for (uint8_t i = 0; i < len; i++) out[i] = wire->read();
  return true;
}

}  // namespace

bool scaleHardwareBegin(TwoWire* w, void (* /*calibration_wait_cb*/)()) {
  wire = w;
  if (!scaleHardwarePresent()) {
    Serial.printf("Weight I2C unit does not acknowledge 0x%02X\n", I2C_ADDR_NAU7802);
    return false;
  }
  uint8_t fw = 0;
  readRegs(REG_FIRMWARE, &fw, 1);
  // The unit's own smoothing off: scale_state.cpp averages and decides when a
  // reading is stable, and a second filter in front of it only slows that down.
  writeReg8(REG_FILTER_LP, 0);
  writeReg8(REG_FILTER_AVG, 1);
  writeReg8(REG_FILTER_EMA, 0);
  Serial.printf("Weight I2C unit firmware %u\n", fw);
  last_read_ms = millis();
  return true;
}

bool scaleHardwarePresent() {
  if (!wire) return false;
  wire->beginTransmission(I2C_ADDR_NAU7802);
  return wire->endTransmission() == 0;
}

bool scaleHardwareAvailable() {
  return scaleHardwarePresent() && millis() - last_read_ms >= SAMPLE_PERIOD_MS;
}

int32_t scaleHardwareReadRaw() {
  uint8_t b[4] = {0};
  last_read_ms = millis();
  if (!readRegs(REG_RAW_ADC, b, 4)) return -1;
  return (int32_t)((uint32_t)b[0] | ((uint32_t)b[1] << 8) |
                   ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24));
}

#endif  // BOARD_TAB5
