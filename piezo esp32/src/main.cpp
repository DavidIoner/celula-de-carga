#include <Arduino.h>
#include <Wire.h>

constexpr uint8_t I2C_SDA_PIN = 19;
constexpr uint8_t I2C_SCL_PIN = 18;
constexpr uint8_t ADS1115_ADDR = 0x48;

constexpr uint8_t ADS_REG_CONVERSION = 0x00;
constexpr uint8_t ADS_REG_CONFIG = 0x01;

// ADS1115 em 860 SPS: uma conversao leva ~1,16 ms.
constexpr uint16_t ADS_OS_SINGLE = 0x8000;
constexpr uint16_t ADS_MODE_SINGLE = 0x0100;
constexpr uint16_t ADS_DR_860SPS = 0x00E0;
constexpr uint16_t ADS_COMP_DISABLE = 0x0003;

// Ganho +/-6.144 V para leitura de sinais ate 5 V.
constexpr uint16_t ADS_PGA_6V144 = 0x0000;
constexpr int32_t ADS_FULL_SCALE_MV = 6144;
constexpr int32_t SIGNAL_ZERO_MV = 2500;

constexpr uint16_t ADS_MUX_SINGLE_ENDED[4] = {
    0x4000, // A0
    0x5000, // A1
    0x6000, // A2
    0x7000  // A3
};

bool writeRegister(uint8_t reg, uint16_t value) {
  Wire.beginTransmission(ADS1115_ADDR);
  Wire.write(reg);
  Wire.write(static_cast<uint8_t>(value >> 8));
  Wire.write(static_cast<uint8_t>(value & 0xFF));
  return Wire.endTransmission() == 0;
}

bool readRegister(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(ADS1115_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(ADS1115_ADDR, static_cast<uint8_t>(2)) != 2) {
    return false;
  }

  const uint16_t msb = Wire.read();
  const uint16_t lsb = Wire.read();
  value = (msb << 8) | lsb;
  return true;
}

bool readAdcFast(uint8_t channel, int16_t &value) {
  const uint16_t config = ADS_OS_SINGLE |
                          ADS_MUX_SINGLE_ENDED[channel] |
                          ADS_PGA_6V144 |
                          ADS_MODE_SINGLE |
                          ADS_DR_860SPS |
                          ADS_COMP_DISABLE;

  if (!writeRegister(ADS_REG_CONFIG, config)) {
    return false;
  }

  // Um pequeno polling evita esperar mais que o necessario.
  const uint32_t startMicros = micros();
  uint16_t status = 0;
  while (true) {
    if (!readRegister(ADS_REG_CONFIG, status)) {
      return false;
    }

    if ((status & ADS_OS_SINGLE) != 0) {
      break;
    }

    if (micros() - startMicros > 5000) {
      return false;
    }

    delayMicroseconds(80);
  }

  uint16_t raw = 0;
  if (!readRegister(ADS_REG_CONVERSION, raw)) {
    return false;
  }

  value = static_cast<int16_t>(raw);
  return true;
}

int32_t rawToCenteredMillivolts(int16_t raw) {
  const int32_t inputMv = (static_cast<int32_t>(raw) * ADS_FULL_SCALE_MV) / 32768;
  return inputMv - SIGNAL_ZERO_MV;
}

bool ads1115Connected() {
  Wire.beginTransmission(ADS1115_ADDR);
  return Wire.endTransmission() == 0;
}

void setup() {
  Serial.begin(921600);
  delay(500);

  Serial.println();
  Serial.println("ESP32 iniciado");
  Serial.println("Serial: 921600 baud");

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(1000000);

  Serial.println("I2C: SDA=19 SCL=18 clock=1000000");

  if (ads1115Connected()) {
    Serial.println("ADS1115 OK");
  } else {
    Serial.println("ADS1115 ERRO");
  }
}

void loop() {
  int16_t rawValues[4];
  int32_t values[4];
  bool ok[4];

  for (uint8_t channel = 0; channel < 4; channel++) {
    ok[channel] = readAdcFast(channel, rawValues[channel]);
    if (ok[channel]) {
      values[channel] = rawToCenteredMillivolts(rawValues[channel]);
    }
  }

  Serial.print('[');
  for (uint8_t channel = 0; channel < 4; channel++) {
    if (channel > 0) {
      Serial.print(',');
    }

    if (ok[channel]) {
      Serial.print(values[channel]);
    } else {
      Serial.print("ERR");
    }
  }
  Serial.println(']');
}
