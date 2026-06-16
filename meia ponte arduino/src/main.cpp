#include <Arduino.h>
#include <EEPROM.h>
#include "HX711.h"

// Ligacao sugerida no Arduino Uno:
// HX711 DT/DOUT -> pino 2
// HX711 SCK/CLK -> pino 3
// HX711 VCC     -> 5 V
// HX711 GND     -> GND
//
// Celula meia ponte:
// use o modulo/arranjo de ponte recomendado para sua celula. O HX711 mede uma
// ponte diferencial completa; uma meia ponte normalmente precisa ser completada
// com outra meia ponte ou resistores de precisao.
constexpr byte HX711_DT_PIN = 2;
constexpr byte HX711_SCK_PIN = 3;

// Ajuste este valor para a massa conhecida usada na calibracao.
constexpr float MASSA_CALIBRACAO_G = 446.0;

// Ganho do HX711:
// 128 = canal A, maior ganho, mais comum para celula de carga
// 64  = canal A, menor ganho
// 32  = canal B
constexpr byte HX711_GAIN = 128;

constexpr byte AMOSTRAS_TARA = 30;
constexpr byte AMOSTRAS_CALIBRACAO = 30;
constexpr byte AMOSTRAS_LEITURA = 10;
constexpr unsigned long INTERVALO_LEITURA_MS = 300;

constexpr int EEPROM_ADDR_MAGIC = 0;
constexpr int EEPROM_ADDR_OFFSET = EEPROM_ADDR_MAGIC + sizeof(uint32_t);
constexpr int EEPROM_ADDR_ESCALA = EEPROM_ADDR_OFFSET + sizeof(long);
constexpr uint32_t EEPROM_MAGIC = 0x48435831UL; // "HCX1"

HX711 balanca;

long offset = 0;
float escala = 1.0;
unsigned long ultimaLeitura = 0;

void imprimirMenu()
{
  Serial.println();
  Serial.println(F("=== HX711 + celula de carga meia ponte ==="));
  Serial.println(F("Comandos:"));
  Serial.println(F("  c - calibrar com massa conhecida"));
  Serial.println(F("  t - tarar/zerar agora"));
  Serial.println(F("  r - apagar calibracao salva"));
  Serial.println();
}

bool hx711Pronto(unsigned long timeoutMs = 2000)
{
  const unsigned long inicio = millis();
  while (!balanca.is_ready()) {
    if (millis() - inicio >= timeoutMs) {
      return false;
    }
    delay(10);
  }
  return true;
}

void salvarCalibracao()
{
  EEPROM.put(EEPROM_ADDR_MAGIC, EEPROM_MAGIC);
  EEPROM.put(EEPROM_ADDR_OFFSET, offset);
  EEPROM.put(EEPROM_ADDR_ESCALA, escala);
}

bool carregarCalibracao()
{
  uint32_t magic = 0;
  EEPROM.get(EEPROM_ADDR_MAGIC, magic);

  if (magic != EEPROM_MAGIC) {
    return false;
  }

  EEPROM.get(EEPROM_ADDR_OFFSET, offset);
  EEPROM.get(EEPROM_ADDR_ESCALA, escala);

  if (escala == 0.0 || isnan(escala) || isinf(escala)) {
    return false;
  }

  balanca.set_offset(offset);
  balanca.set_scale(escala);
  return true;
}

void apagarCalibracao()
{
  uint32_t magic = 0;
  EEPROM.put(EEPROM_ADDR_MAGIC, magic);
  offset = 0;
  escala = 1.0;
  balanca.set_offset(offset);
  balanca.set_scale(escala);
  Serial.println(F("Calibracao apagada. Envie 'c' para calibrar novamente."));
}

void tarar()
{
  if (!hx711Pronto()) {
    Serial.println(F("Erro: HX711 nao respondeu. Verifique DT, SCK, VCC e GND."));
    return;
  }

  Serial.println(F("Remova qualquer peso. Tarando..."));
  delay(1500);

  balanca.tare(AMOSTRAS_TARA);
  offset = balanca.get_offset();
  balanca.set_offset(offset);
  salvarCalibracao();

  Serial.print(F("Tara concluida. Offset = "));
  Serial.println(offset);
}

void calibrar()
{
  if (!hx711Pronto()) {
    Serial.println(F("Erro: HX711 nao respondeu. Verifique a ligacao do modulo."));
    return;
  }

  Serial.println();
  Serial.println(F("Calibracao iniciada."));
  Serial.println(F("1) Remova qualquer peso da celula."));
  Serial.println(F("Aguardando estabilizar..."));
  delay(3000);

  balanca.tare(AMOSTRAS_TARA);
  offset = balanca.get_offset();
  balanca.set_offset(offset);

  Serial.print(F("Offset medido: "));
  Serial.println(offset);
  Serial.println();
  Serial.print(F("2) Coloque a massa conhecida de "));
  Serial.print(MASSA_CALIBRACAO_G, 2);
  Serial.println(F(" g."));
  Serial.println(F("Aguardando estabilizar..."));
  delay(5000);

  const float leituraSemEscala = balanca.get_value(AMOSTRAS_CALIBRACAO);

  if (leituraSemEscala == 0.0) {
    Serial.println(F("Erro: variacao zero. Confira a ponte, a alimentacao e os fios do HX711."));
    return;
  }

  escala = leituraSemEscala / MASSA_CALIBRACAO_G;
  balanca.set_scale(escala);
  salvarCalibracao();

  Serial.println();
  Serial.println(F("Calibracao salva na EEPROM."));
  Serial.print(F("Offset = "));
  Serial.println(offset);
  Serial.print(F("Escala = "));
  Serial.println(escala, 6);
  Serial.println(F("Se o peso ficar negativo, inverta A+ com A- ou use a escala com sinal invertido."));
}

void lerPeso()
{
  if (millis() - ultimaLeitura < INTERVALO_LEITURA_MS) {
    return;
  }
  ultimaLeitura = millis();

  if (!balanca.is_ready()) {
    Serial.println(F("HX711 nao pronto."));
    return;
  }

  const float pesoG = balanca.get_units(AMOSTRAS_LEITURA);
  const float pesoKg = pesoG / 1000.0;

  Serial.print(F("Peso: "));
  Serial.print(pesoG, 1);
  Serial.print(F(" g  |  "));
  Serial.print(pesoKg, 4);
  Serial.println(F(" kg"));
}

void tratarSerial()
{
  if (!Serial.available()) {
    return;
  }

  const char comando = tolower(Serial.read());

  switch (comando) {
    case 'c':
      calibrar();
      break;
    case 't':
      tarar();
      break;
    case 'r':
      apagarCalibracao();
      break;
    case '\n':
    case '\r':
      break;
    default:
      imprimirMenu();
      break;
  }
}

void setup()
{
  Serial.begin(9600);
  delay(500);

  balanca.begin(HX711_DT_PIN, HX711_SCK_PIN);
  balanca.set_gain(HX711_GAIN);

  imprimirMenu();

  if (carregarCalibracao()) {
    Serial.println(F("Calibracao carregada da EEPROM."));
    Serial.print(F("Offset = "));
    Serial.println(offset);
    Serial.print(F("Escala = "));
    Serial.println(escala, 6);
  } else {
    Serial.println(F("Nenhuma calibracao salva. Envie 'c' no Monitor Serial para calibrar."));
  }
}

void loop()
{
  tratarSerial();
  lerPeso();
}
