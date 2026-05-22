#include "HX711.h"

#define DT  19
#define SCK 18

HX711 scale;

// ======= SEUS VALORES =======
long offsetA = -192317;
long offsetB = 97899;

float calFactorA = -174.175735;
float calFactorB = -51.051201;
// ============================


// Leitura média por canal
long readAverage(int times, int gain) {
  scale.set_gain(gain);
  delay(2000); // tempo para estabilizar após trocar canal

  long sum = 0;
  for (int i = 0; i < times; i++) {
    while (!scale.is_ready());
    sum += scale.read();
  }
  return sum / times;
}


void setup() {
  Serial.begin(115200);
  scale.begin(DT, SCK);

  Serial.println("Iniciando leitura...");
  delay(1000);
}

void loop() {

  long rawA = readAverage(5, 128);
  long rawB = readAverage(5, 32);

  float pesoA = (rawA - offsetA) / calFactorA;
  float pesoB = (rawB - offsetB) / calFactorB;

  Serial.print("A: ");
  Serial.print(pesoA, 2);
  Serial.print(" g | B: ");
  Serial.print(pesoB, 2);
  Serial.println(" g");

  delay(300);
}


