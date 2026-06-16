#include <Arduino.h>
#include <Adafruit_ADS1X15.h>
#include <Wire.h>

constexpr uint8_t I2C_SDA_PIN = 2;
constexpr uint8_t I2C_SCL_PIN = 4;
constexpr uint32_t I2C_CLOCK_HZ = 400000;
constexpr uint32_t SERIAL_BAUD = 500000;

Adafruit_ADS1115 ads;

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(200);

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(I2C_CLOCK_HZ);

  if (!ads.begin(0x48, &Wire)) {
    Serial.println("ADS1115 nao encontrado");
    while (true) {
      delay(1000);
    }
  }

  ads.setGain(GAIN_TWOTHIRDS);          // +/-6.144 V, melhor para sinais ate 5 V
  ads.setDataRate(RATE_ADS1115_860SPS); // leitura mais rapida do ADS1115
}

void loop() {
  const int16_t a0 = ads.readADC_SingleEnded(0);
  const int16_t a1 = ads.readADC_SingleEnded(1);
  const int16_t a2 = ads.readADC_SingleEnded(2);
  const int16_t a3 = ads.readADC_SingleEnded(3);

  Serial.print('[');
  Serial.print(a0);
  Serial.print(',');
  Serial.print(a1);
  Serial.print(',');
  Serial.print(a2);
  Serial.print(',');
  Serial.print(a3);
  Serial.println(']');
}
