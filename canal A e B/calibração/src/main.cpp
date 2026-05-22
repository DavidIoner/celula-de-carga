#include "HX711.h"

#define DT  19
#define SCK 18

HX711 scale;

// Pesos conhecidos (em gramas)
#define PESO_A 376.7
#define PESO_B 220.7

long offsetA = 0;
long offsetB = 0;


// Leitura média por canal
long readAverage(int times, int gain) {
  scale.set_gain(gain);
  delay(5000); // estabilização após troca de canal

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

  Serial.println("Iniciando...");

  // Garante canal A inicial
  scale.set_gain(128);
  delay(1000);

  // =========================
  // TARA
  // =========================
  Serial.println("Remova todos os pesos (TARA em 3s)...");
  delay(3000);

  offsetA = readAverage(20, 128);
  offsetB = readAverage(20, 32);

  Serial.println("Tara concluída.");
  Serial.println("Coloque os pesos nas células...");
  Serial.println("Aguardando 10 segundos...");
  delay(10000);

  // =========================
  // LEITURA COM PESO
  // =========================
  Serial.println("Lendo valores para calibração...");

  long leituraA = readAverage(25, 128) - offsetA;
  long leituraB = readAverage(25, 32)  - offsetB;

  float calFactorA = leituraA / PESO_A;
  float calFactorB = leituraB / PESO_B;

  // =========================
  // RESULTADO FINAL
  // =========================
  Serial.println("\n=== RESULTADO COMPLETO ===");

  Serial.print("OFFSET_A: ");
  Serial.println(offsetA);

  Serial.print("OFFSET_B: ");
  Serial.println(offsetB);

  Serial.print("CAL_FACTOR_A: ");
  Serial.println(calFactorA, 6);

  Serial.print("CAL_FACTOR_B: ");
  Serial.println(calFactorB, 6);

  Serial.println("==========================");
  Serial.println("Copie esses valores para seu código final.");

}

void loop() {
  // Execução única
}


