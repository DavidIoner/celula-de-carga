#include <Arduino.h>

constexpr uint8_t HX711_SCK_PIN = 23;
constexpr uint8_t HX711_DOUT_PINS[4] = {16, 17, 21, 22};

constexpr float KNOWN_WEIGHT_G = 446.0f;
constexpr uint16_t SETTLE_SECONDS = 8;
constexpr uint16_t TARE_SAMPLES = 24;
constexpr uint16_t LOAD_SAMPLES = 32;
constexpr uint32_t HX711_READY_TIMEOUT_US = 150000;

float scaleRawPerGramByCell[4] = {0.0f, 0.0f, 0.0f, 0.0f};

int32_t signExtend24(uint32_t value) {
  if ((value & 0x800000) != 0) {
    value |= 0xFF000000;
  }

  return static_cast<int32_t>(value);
}

bool waitHx711Ready(uint8_t doutPin, uint32_t timeoutUs) {
  const uint32_t startMicros = micros();

  while (micros() - startMicros < timeoutUs) {
    if (digitalRead(doutPin) == LOW) {
      return true;
    }
    delayMicroseconds(100);
  }

  return false;
}

bool readHx711(uint8_t doutPin, int32_t &value) {
  if (!waitHx711Ready(doutPin, HX711_READY_TIMEOUT_US)) {
    return false;
  }

  uint32_t raw = 0;
  noInterrupts();

  for (uint8_t bit = 0; bit < 24; bit++) {
    digitalWrite(HX711_SCK_PIN, HIGH);
    delayMicroseconds(1);
    raw = (raw << 1) | digitalRead(doutPin);
    digitalWrite(HX711_SCK_PIN, LOW);
    delayMicroseconds(1);
  }

  // Pulso 25: canal A, ganho 128.
  digitalWrite(HX711_SCK_PIN, HIGH);
  delayMicroseconds(1);
  digitalWrite(HX711_SCK_PIN, LOW);

  interrupts();

  value = signExtend24(raw);
  return true;
}

bool averageHx711(uint8_t doutPin, uint16_t samples, int32_t &average) {
  int64_t sum = 0;
  uint16_t validSamples = 0;

  while (validSamples < samples) {
    int32_t value = 0;
    if (readHx711(doutPin, value)) {
      sum += value;
      validSamples++;
    } else {
      Serial.print("Timeout lendo DOUT ");
      Serial.println(doutPin);
    }
  }

  average = static_cast<int32_t>(sum / samples);
  return true;
}

void countdown(uint16_t seconds) {
  for (int16_t remaining = seconds; remaining > 0; remaining--) {
    Serial.print("Iniciando em ");
    Serial.print(remaining);
    Serial.println(" s");
    delay(1000);
  }
}

float calibrateCell(uint8_t doutPin, uint8_t cellNumber) {
  Serial.println();
  Serial.print("Celula ");
  Serial.print(cellNumber);
  Serial.print(" - DOUT ");
  Serial.println(doutPin);

  Serial.println("Remova o peso desta celula para fazer a tara.");
  countdown(SETTLE_SECONDS);

  int32_t tareRaw = 0;
  averageHx711(doutPin, TARE_SAMPLES, tareRaw);

  Serial.print("Tara raw: ");
  Serial.println(tareRaw);
  Serial.print("Coloque o peso de ");
  Serial.print(KNOWN_WEIGHT_G, 1);
  Serial.println(" g nesta celula.");
  countdown(SETTLE_SECONDS);

  int32_t loadedRaw = 0;
  averageHx711(doutPin, LOAD_SAMPLES, loadedRaw);

  const int32_t deltaRaw = loadedRaw - tareRaw;
  const float scaleRawPerGram = static_cast<float>(deltaRaw) / KNOWN_WEIGHT_G;

  Serial.print("Leitura com peso raw: ");
  Serial.println(loadedRaw);
  Serial.print("Delta raw: ");
  Serial.println(deltaRaw);
  Serial.print("Escala celula ");
  Serial.print(cellNumber);
  Serial.print(" DOUT ");
  Serial.print(doutPin);
  Serial.print(": ");
  Serial.print(scaleRawPerGram, 6);
  Serial.println(" raw/g");

  return scaleRawPerGram;
}

void printScaleValue(float value) {
  Serial.print(value, 6);
  Serial.print('f');
}

void printCopyPasteSummary() {
  Serial.println();
  Serial.println("Resumo pronto para copiar no codigo de leitura:");
  Serial.println("constexpr uint8_t HX711_DOUT_PINS[4] = {22, 21, 17, 16};");
  Serial.println("constexpr float HX711_RAW_PER_GRAM[4] = {");
  Serial.print("    ");
  printScaleValue(scaleRawPerGramByCell[3]);
  Serial.println(", // DOUT 22");
  Serial.print("    ");
  printScaleValue(scaleRawPerGramByCell[2]);
  Serial.println(", // DOUT 21");
  Serial.print("    ");
  printScaleValue(scaleRawPerGramByCell[1]);
  Serial.println(", // DOUT 17");
  Serial.print("    ");
  printScaleValue(scaleRawPerGramByCell[0]);
  Serial.println("  // DOUT 16");
  Serial.println("};");
  Serial.println();
  Serial.println("Ordem calibrada: DOUT=[16,17,21,22]");
  Serial.print("Escalas raw/g: [");
  for (uint8_t index = 0; index < 4; index++) {
    if (index > 0) {
      Serial.print(',');
    }
    Serial.print(scaleRawPerGramByCell[index], 6);
  }
  Serial.println(']');
}

void setup() {
  Serial.begin(921600);
  delay(500);

  pinMode(HX711_SCK_PIN, OUTPUT);
  digitalWrite(HX711_SCK_PIN, LOW);

  for (uint8_t index = 0; index < 4; index++) {
    pinMode(HX711_DOUT_PINS[index], INPUT);
  }

  Serial.println();
  Serial.println("Calibracao das celulas de carga");
  Serial.println("Serial: 921600 baud");
  Serial.println("SCK=23 DOUT em ordem=[16,17,21,22]");
  Serial.println("Use o mesmo peso de 446 g, uma celula por vez.");
  delay(2000);

  for (uint8_t index = 0; index < 4; index++) {
    scaleRawPerGramByCell[index] = calibrateCell(HX711_DOUT_PINS[index], index + 1);
  }

  Serial.println();
  Serial.println("Calibracao concluida.");
  printCopyPasteSummary();
}

void loop() {
  delay(1000);
}
