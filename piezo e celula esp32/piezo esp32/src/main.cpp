#include <Arduino.h>
#include <Wire.h>

constexpr uint8_t I2C_SDA_PIN = 19;
constexpr uint8_t I2C_SCL_PIN = 18;
constexpr uint8_t ADS1115_ADDR = 0x48;

constexpr uint8_t HX711_SCK_PIN = 23;
constexpr uint8_t HX711_DOUT_PINS[4] = {16, 17, 21, 22};
constexpr float HX711_RAW_PER_GRAM[4] = {
    -49.663677f, // DOUT 16
    -52.188339f, // DOUT 17
    -53.721973f, // DOUT 21
    -53.811661f  // DOUT 22
};
constexpr uint32_t HX711_READY_TIMEOUT_US = 150000;
constexpr uint16_t HX711_TARE_SAMPLES = 32;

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

int32_t loadCellOffsets[4] = {0, 0, 0, 0};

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

uint8_t hx711ReadyMask() {
  uint8_t mask = 0;

  for (uint8_t index = 0; index < 4; index++) {
    if (digitalRead(HX711_DOUT_PINS[index]) == LOW) {
      mask |= (1 << index);
    }
  }

  return mask;
}

uint8_t waitHx711Ready(uint32_t timeoutUs) {
  const uint32_t startMicros = micros();
  uint8_t mask = 0;

  do {
    mask = hx711ReadyMask();
    if (mask == 0x0F) {
      return mask;
    }
  } while (micros() - startMicros < timeoutUs);

  return mask;
}

int32_t signExtend24(uint32_t value) {
  if ((value & 0x800000) != 0) {
    value |= 0xFF000000;
  }

  return static_cast<int32_t>(value);
}

uint8_t readHx711All(int32_t values[4]) {
  const uint8_t readyMask = waitHx711Ready(HX711_READY_TIMEOUT_US);
  uint32_t raw[4] = {0, 0, 0, 0};

  if (readyMask == 0) {
    return 0;
  }

  noInterrupts();

  for (uint8_t bit = 0; bit < 24; bit++) {
    digitalWrite(HX711_SCK_PIN, HIGH);
    delayMicroseconds(1);

    for (uint8_t index = 0; index < 4; index++) {
      if ((readyMask & (1 << index)) != 0) {
        raw[index] = (raw[index] << 1) | digitalRead(HX711_DOUT_PINS[index]);
      }
    }

    digitalWrite(HX711_SCK_PIN, LOW);
    delayMicroseconds(1);
  }

  // Pulso 25: canal A, ganho 128.
  digitalWrite(HX711_SCK_PIN, HIGH);
  delayMicroseconds(1);
  digitalWrite(HX711_SCK_PIN, LOW);

  interrupts();

  for (uint8_t index = 0; index < 4; index++) {
    if ((readyMask & (1 << index)) != 0) {
      values[index] = signExtend24(raw[index]);
    }
  }

  return readyMask;
}

void tareLoadCells() {
  int64_t sums[4] = {0, 0, 0, 0};
  uint16_t counts[4] = {0, 0, 0, 0};

  Serial.print("Tarando celulas de carga com ");
  Serial.print(HX711_TARE_SAMPLES);
  Serial.println(" amostras. Deixe sem carga.");

  while (counts[0] < HX711_TARE_SAMPLES ||
         counts[1] < HX711_TARE_SAMPLES ||
         counts[2] < HX711_TARE_SAMPLES ||
         counts[3] < HX711_TARE_SAMPLES) {
    int32_t values[4] = {0, 0, 0, 0};
    const uint8_t okMask = readHx711All(values);

    for (uint8_t index = 0; index < 4; index++) {
      if ((okMask & (1 << index)) != 0 && counts[index] < HX711_TARE_SAMPLES) {
        sums[index] += values[index];
        counts[index]++;
      }
    }
  }

  Serial.print("Offsets HX711: [");
  for (uint8_t index = 0; index < 4; index++) {
    if (index > 0) {
      Serial.print(',');
    }

    loadCellOffsets[index] = static_cast<int32_t>(sums[index] / counts[index]);
    Serial.print(loadCellOffsets[index]);
  }
  Serial.println(']');
}

void printList4(const int32_t values[4], uint8_t okMask) {
  Serial.print('[');
  for (uint8_t index = 0; index < 4; index++) {
    if (index > 0) {
      Serial.print(',');
    }

    if ((okMask & (1 << index)) != 0) {
      Serial.print(values[index]);
    } else {
      Serial.print("ERR");
    }
  }
  Serial.print(']');
}

void printList4(const float values[4], uint8_t okMask, uint8_t decimals) {
  Serial.print('[');
  for (uint8_t index = 0; index < 4; index++) {
    if (index > 0) {
      Serial.print(',');
    }

    if ((okMask & (1 << index)) != 0) {
      Serial.print(values[index], decimals);
    } else {
      Serial.print("ERR");
    }
  }
  Serial.print(']');
}

void setup() {
  Serial.begin(921600);
  delay(500);

  Serial.println();
  Serial.println("ESP32 iniciado");
  Serial.println("Serial: 921600 baud");

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(1000000);

  pinMode(HX711_SCK_PIN, OUTPUT);
  digitalWrite(HX711_SCK_PIN, LOW);
  for (uint8_t index = 0; index < 4; index++) {
    pinMode(HX711_DOUT_PINS[index], INPUT);
  }

  Serial.println("I2C: SDA=19 SCL=18 clock=1000000");
  Serial.println("HX711: SCK=23 DOUT=[16,17,21,22]");
  Serial.println("HX711: escalas raw/g=[-49.663677,-52.188339,-53.721973,-53.811661]");

  if (ads1115Connected()) {
    Serial.println("ADS1115 OK");
  } else {
    Serial.println("ADS1115 ERRO");
  }

  const uint8_t hxReadyAtBoot = waitHx711Ready(HX711_READY_TIMEOUT_US);
  Serial.print("HX711 prontos no boot: 0b");
  for (int8_t bit = 3; bit >= 0; bit--) {
    Serial.print((hxReadyAtBoot & (1 << bit)) != 0 ? '1' : '0');
  }
  Serial.println();

  Serial.println("Nova tara no boot.");
  tareLoadCells();
}

void loop() {
  int16_t rawValues[4];
  int32_t piezoMv[4];
  int32_t loadRaw[4];
  float loadGrams[4];
  uint8_t piezoOkMask = 0;
  uint8_t hxOkMask = 0;

  hxOkMask = readHx711All(loadRaw);
  for (uint8_t index = 0; index < 4; index++) {
    if ((hxOkMask & (1 << index)) != 0) {
      loadRaw[index] -= loadCellOffsets[index];
      loadGrams[index] = static_cast<float>(loadRaw[index]) / HX711_RAW_PER_GRAM[index];
    }
  }

  for (uint8_t channel = 0; channel < 4; channel++) {
    if (readAdcFast(channel, rawValues[channel])) {
      piezoMv[channel] = rawToCenteredMillivolts(rawValues[channel]);
      piezoOkMask |= (1 << channel);
    }
  }

  Serial.print("P:");
  printList4(piezoMv, piezoOkMask);
  Serial.print(",G:");
  printList4(loadGrams, hxOkMask, 2);
  Serial.print(",Hraw:");
  printList4(loadRaw, hxOkMask);
  Serial.println();
}
