#include "HX711.h"
#include <Preferences.h>

#define DT_PIN  25
#define SCK_PIN 26
#define CAL_PIN 34

HX711 scale;
Preferences prefs;

float pesoCalibracao = 190.0; // peso conhecido em gramas

// =====================================================
// CONFIGURACOES HX711
// =====================================================

// ganho:
// 128 -> canal A
// 64  -> canal A
// 32  -> canal B
#define HX711_GAIN 128

// quantidade de leituras para media
#define MEDIA_CAL     50
#define MEDIA_LEITURA  2

// tempo para estabilizacao
#define TEMPO_ESTABILIZACAO 5000

// variaveis globais
long offset = 0;
float fator = 1.0;

void salvarCalibracao() {
  prefs.begin("hx711", false);
  prefs.putLong("offset", offset);
  prefs.putFloat("fator", fator);
  prefs.putBool("valido", true);
  prefs.end();
}

bool carregarCalibracao() {
  prefs.begin("hx711", true);
  bool valido = prefs.getBool("valido", false);

  if (valido) {
    offset = prefs.getLong("offset", 0);
    fator = prefs.getFloat("fator", 1.0);
  }

  prefs.end();
  return valido;
}

void calibrar() {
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

  // leitura bruta media
  long leitura = scale.get_value(MEDIA_CAL);

  Serial.println("\nLEITURA BRUTA:");
  Serial.println(leitura);

  // calcula fator
  fator = (float)leitura / pesoCalibracao;
  Serial.println(fator);
  fator = round(fator * 10000.0) / 10000.0;
  Serial.println(fator);

  salvarCalibracao();
  Serial.println("\nCalibracao salva na memoria.");
}

void setup() {

  Serial.begin(115200);
  pinMode(CAL_PIN, INPUT);

  // inicializa HX711
  scale.begin(DT_PIN, SCK_PIN);

  // configura ganho
  scale.set_gain(HX711_GAIN);

  Serial.println("\n==============================");
  Serial.println("CALIBRACAO HX711");
  Serial.println("==============================");

  Serial.print("Ganho configurado: ");
  Serial.println(HX711_GAIN);

  bool calibracaoSalva = carregarCalibracao();
  bool pedirCalibracao = digitalRead(CAL_PIN) == HIGH;

  if (!calibracaoSalva) {
    Serial.println("\nNenhuma calibracao salva encontrada.");
    calibrar();
  } else if (pedirCalibracao) {
    Serial.println("\nPino 34 em nivel alto. Iniciando nova calibracao.");
    calibrar();
  } else {
    Serial.println("\nCalibracao salva carregada da memoria.");
  }

  Serial.println("\n==============================");
  Serial.println("RESULTADO FINAL");
  Serial.println("==============================");

  Serial.print("#define OFFSET ");
  Serial.println(offset);

  Serial.print("#define SCALE ");
  Serial.println(fator, 4);

  // aplica configuracao calculada/carregada
  scale.set_offset(offset);
  scale.set_scale(fator);

  Serial.println("\n==============================");
  Serial.println("LEITURA CONTINUA");
  Serial.println("==============================");
}

void loop() {

  // media de leituras em kg
  float pesoKg = scale.get_units(MEDIA_LEITURA) / 1000.0;

  Serial.print("Peso: ");
  Serial.print(pesoKg, 3);
  Serial.println(" kg");

  delay(100);
}
