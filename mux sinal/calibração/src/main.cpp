#include <HX711.h>

#define DT_PIN   26
#define SCK_PIN  27

#define S0_PIN   33
#define S1_PIN   32
#define S2_PIN   35
#define S3_PIN   34

#define NUM_CHANNELS 2

HX711 scale;

const float CAL_WEIGHT_GRAMS = 190.0;

// quantidade de amostras
const int DISCARD_READS = 15;
const int AVG_READS = 30;

void selectChannel(uint8_t channel)
{
  digitalWrite(S0_PIN, channel & 0x01);
  digitalWrite(S1_PIN, (channel >> 1) & 0x01);
  digitalWrite(S2_PIN, (channel >> 2) & 0x01);
  digitalWrite(S3_PIN, (channel >> 3) & 0x01);
}

long averageRaw(int discardReads, int avgReads)
{
  long sum = 0;

  // descarta leituras iniciais
  for (int i = 0; i < discardReads; i++)
  {
    scale.read();
    delay(50);
  }

  // média das leituras válidas
  for (int i = 0; i < avgReads; i++)
  {
    sum += scale.read();
    delay(50);
  }

  return sum / avgReads;
}

void setup()
{
  Serial.begin(115200);

  pinMode(S0_PIN, OUTPUT);
  pinMode(S1_PIN, OUTPUT);
  pinMode(S2_PIN, OUTPUT);
  pinMode(S3_PIN, OUTPUT);

  scale.begin(DT_PIN, SCK_PIN);

  Serial.println("\n======================================");
  Serial.println("CALIBRACAO MULTIPLEXADA HX711");
  Serial.println("======================================");

  delay(2000);

  for (int ch = 0; ch < NUM_CHANNELS; ch++)
  {
    Serial.println("\n--------------------------------------");
    Serial.print("CANAL ");
    Serial.println(ch);

    // seleciona canal
    selectChannel(ch);

    // tempo de estabilização do mux + HX711
    Serial.println("Aguardando estabilizacao...");
    delay(1000);

    // limpa leituras residuais
    while (scale.is_ready())
    {
      scale.read();
      delay(10);
    }

    Serial.println("\nRETIRE TODO O PESO");
    Serial.println("Pressione ENTER para continuar");

    while (!Serial.available())
    {
      delay(10);
    }

    while (Serial.available())
      Serial.read();

    delay(1000);

    long offset = averageRaw(DISCARD_READS, AVG_READS);

    Serial.print("OFFSET: ");
    Serial.println(offset);

    Serial.println("\nCOLOQUE O PESO DE 190g");
    Serial.println("Pressione ENTER quando estiver estavel");

    while (!Serial.available())
    {
      delay(10);
    }

    while (Serial.available())
      Serial.read();

    delay(1000);

    long loadedValue = averageRaw(DISCARD_READS, AVG_READS);

    Serial.print("RAW COM PESO: ");
    Serial.println(loadedValue);

    float calibrationFactor =
      (loadedValue - offset) / CAL_WEIGHT_GRAMS;

    Serial.print("FATOR DE CALIBRACAO: ");
    Serial.println(calibrationFactor, 6);

    Serial.println("\nResumo:");
    Serial.print("Canal ");
    Serial.println(ch);

    Serial.print("Offset = ");
    Serial.println(offset);

    Serial.print("Scale = ");
    Serial.println(calibrationFactor, 6);

    delay(2000);
  }

  Serial.println("\n======================================");
  Serial.println("CALIBRACAO FINALIZADA");
  Serial.println("======================================");
}

void loop()
{
}