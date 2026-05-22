#include "HX711.h"

#define DT_PIN  25
#define SCK_PIN 26

HX711 scale;

float pesoCalibracao = 190.0; // peso conhecido em gramas

// =====================================================
// CONFIGURACOES HX711
// =====================================================

// ganho:
// 128 -> canal A
// 64  -> canal A
// 32  -> canal B
#define HX711_GAIN 128

// quantidade de leituras para média
#define MEDIA_CAL     50
#define MEDIA_LEITURA  2

// tempo para estabilização
#define TEMPO_ESTABILIZACAO 5000

// variáveis globais
long offset = 0;
float fator = 1.0;

void setup() {

  Serial.begin(115200);

  // inicializa HX711
  scale.begin(DT_PIN, SCK_PIN);

  // configura ganho
  scale.set_gain(HX711_GAIN);

  Serial.println("\n==============================");
  Serial.println("CALIBRACAO HX711");
  Serial.println("==============================");

  Serial.print("Ganho configurado: ");
  Serial.println(HX711_GAIN);

  Serial.println("\nRemova qualquer peso da balanca.");
  Serial.println("Aguardando estabilizacao...");

  delay(TEMPO_ESTABILIZACAO);

  Serial.println("Tarando...");

  // define offset 
  scale.tare(MEDIA_CAL);

  offset = scale.get_offset();

  Serial.println("\nOFFSET ENCONTRADO:");
  Serial.println(offset);

  Serial.println("\nColoque o peso de calibracao.");
  Serial.print("Peso esperado: ");
  Serial.print(pesoCalibracao);
  Serial.println(" g");

  delay(TEMPO_ESTABILIZACAO);

  Serial.println("Lendo valor...");

  // leitura bruta média
  long leitura = scale.get_value(MEDIA_CAL);

  Serial.println("\nLEITURA BRUTA:");
  Serial.println(leitura);

  // calcula fator
  fator = (float)leitura / pesoCalibracao;
  Serial.println(fator);
  fator = round(fator * 10000.0) / 10000.0;
  Serial.println(fator);

  Serial.println("\n==============================");
  Serial.println("RESULTADO FINAL");
  Serial.println("==============================");

  Serial.print("#define OFFSET ");
  Serial.println(offset);

  Serial.print("#define SCALE ");
  Serial.println(fator, 6);

  // aplica configuração calculada
  scale.set_offset(offset);
  scale.set_scale(fator);

  Serial.println("\n==============================");
  Serial.println("LEITURA CONTINUA");
  Serial.println("==============================");
}

void loop() {

  // média de leituras
  float peso = scale.get_units(MEDIA_LEITURA);

  Serial.print("Peso: ");
  Serial.print(peso, 10);
  Serial.println(" g");

  delay(100);
}