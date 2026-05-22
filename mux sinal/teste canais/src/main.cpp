#include <HX711.h>

#define DT_PIN   26
#define SCK_PIN  27

#define S0_PIN   33
#define S1_PIN   32
#define S2_PIN   25
#define S3_PIN   14

HX711 scale;

// ======================
// CALIBRAÇÃO
// ======================

float calibrationFactor[2] =
{
  -212.199997,
  -207.626312
};

long offsets[2] =
{
  -188713,
   439616
};

// ======================

const int DISCARD_READS = 10;
const int AVG_READS = 15;

void selectChannel(uint8_t channel)
{
  digitalWrite(S0_PIN, channel & 0x01);
  digitalWrite(S1_PIN, (channel >> 1) & 0x01);
  digitalWrite(S2_PIN, (channel >> 2) & 0x01);
  digitalWrite(S3_PIN, (channel >> 3) & 0x01);
}

float readWeight(uint8_t channel)
{
  selectChannel(channel);

  // tempo para estabilizar mux + HX711
  delay(1000);

  // descarta leituras iniciais
  for (int i = 0; i < DISCARD_READS; i++)
  {
    scale.read();
    delay(20);
  }

  long sum = 0;

  // média das leituras
  for (int i = 0; i < AVG_READS; i++)
  {
    sum += scale.read();
    delay(20);
  }

  long raw = sum / AVG_READS;

  // conversão para gramas
  float weight =
    (raw - offsets[channel]) / calibrationFactor[channel];

  return weight;
}

void setup()
{
  Serial.begin(115200);

  pinMode(S0_PIN, OUTPUT);
  pinMode(S1_PIN, OUTPUT);
  pinMode(S2_PIN, OUTPUT);
  pinMode(S3_PIN, OUTPUT);

  scale.begin(DT_PIN, SCK_PIN);

  Serial.println("\nInicializando...");
  delay(2000);
}

void loop()
{
  float peso0 = readWeight(0);
  float peso1 = readWeight(1);

  Serial.println("--------------------------------");

  Serial.print("Celula 0: ");
  Serial.print(peso0, 2);
  Serial.println(" g");

  Serial.print("Celula 1: ");
  Serial.print(peso1, 2);
  Serial.println(" g");


  delay(500);
}