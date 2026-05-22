#include "HX711.h"

// HX711
#define DT  19
#define SCK 18

HX711 scale;

// MUX
#define S0 12
#define S1 14
#define S2 27
#define S3 26

float peso1 = 376.7;
float peso2 = 376.7;

#define TEMPO_ESTABILIZACAO 1500
#define NUM_DESCARTE 15
#define NUM_LEITURAS 20

void selecionarCanalMUX(int canal) {
  digitalWrite(S0, canal & 0x01);
  digitalWrite(S1, (canal >> 1) & 0x01);
  digitalWrite(S2, (canal >> 2) & 0x01);
  digitalWrite(S3, (canal >> 3) & 0x01);
}

// 🔴 RESET FORÇADO DO HX711
void resetHX711() {
  scale.power_down();
  delay(50);
  scale.power_up();
  delay(500);
}

// descarta leituras ruins após troca
void descartarLeituras(int n) {
  for (int i = 0; i < n; i++) {
    scale.read();
    delay(20);
  }
}

long mediaLeituras(int n) {
  long soma = 0;
  for (int i = 0; i < n; i++) {
    soma += scale.read();
    delay(20);
  }
  return soma / n;
}

void prepararLeitura(int canal) {
  selecionarCanalMUX(canal);
  delay(TEMPO_ESTABILIZACAO);

  resetHX711();

  descartarLeituras(NUM_DESCARTE);
}

void calibrarCelula(int canal, float peso, long &offset, float &fator) {

  Serial.print("\nCanal ");
  Serial.println(canal);

  Serial.println("Remova qualquer peso...");
  delay(3000);

  prepararLeitura(canal);
  offset = mediaLeituras(NUM_LEITURAS);

  Serial.print("OFFSET: ");
  Serial.println(offset);

  Serial.println("Coloque o peso conhecido...");
  delay(5000);

  prepararLeitura(canal);
  long leitura_com_peso = mediaLeituras(NUM_LEITURAS);

  Serial.print("Leitura com peso: ");
  Serial.println(leitura_com_peso);

  fator = (leitura_com_peso - offset) / peso;

  Serial.print("Fator de calibracao: ");
  Serial.println(fator, 6);
}

void confirmarMUX() {
  Serial.println("\nConfirmando canais 14 e 15...");

  selecionarCanalMUX(14);
  Serial.println("Canal 14 ativo");
  delay(2000);

  selecionarCanalMUX(15);
  Serial.println("Canal 15 ativo");
  delay(2000);

  selecionarCanalMUX(0);
}

void setup() {
  Serial.begin(115200);

  pinMode(S0, OUTPUT);
  pinMode(S1, OUTPUT);
  pinMode(S2, OUTPUT);
  pinMode(S3, OUTPUT);

  scale.begin(DT, SCK);

  Serial.println("=== CALIBRACAO INICIADA ===");

  long offset1, offset2;
  float fator1, fator2;

  calibrarCelula(0, peso1, offset1, fator1);
  calibrarCelula(1, peso2, offset2, fator2);

  Serial.println("\n=== RESULTADOS FINAIS ===");

  Serial.println("\nCelula 1:");
  Serial.print("OFFSET_1: "); Serial.println(offset1);
  Serial.print("CAL_FACTOR_1: "); Serial.println(fator1, 6);

  Serial.println("\nCelula 2:");
  Serial.print("OFFSET_2: "); Serial.println(offset2);
  Serial.print("CAL_FACTOR_2: "); Serial.println(fator2, 6);

  confirmarMUX();
}

void loop() {
}