#include <Arduino.h>
#include <BluetoothSerial.h>
#include <SD.h>
#include <SPI.h>
#include <Wire.h>

constexpr uint8_t I2C_SDA_PIN = 19;
constexpr uint8_t I2C_SCL_PIN = 18;
constexpr uint8_t ADS1115_ADDR = 0x48;
constexpr char BLUETOOTH_DEVICE_NAME[] = "ESP32_PIEZO_LOG";

constexpr uint8_t HX711_SCK_PIN = 23;
constexpr uint8_t HX711_RATE_PIN = 25;  // RATE em GND => ~10 SPS
constexpr uint8_t HX711_DOUT_PINS[4] = {16, 17, 21, 22};
constexpr float HX711_RAW_PER_GRAM[4] = {
-47.141575f,-47.139324f,-47.222473f,-47.284271f
};
constexpr uint32_t HX711_READY_TIMEOUT_US = 200000;  // ~200 ms para 10 SPS
constexpr uint16_t HX711_TARE_SAMPLES = 32;
constexpr uint32_t HX711_TARE_TIMEOUT_MS = 8000;  // evita travar se alguma celula nao responder
constexpr uint32_t ADS_SAMPLE_INTERVAL_US = 5000;  // 200 conjuntos/s maximo no log SD.
constexpr uint16_t SD_FLUSH_EVERY_SAMPLES = 100;

constexpr uint8_t STOP_PIN = 34;  // GPIO34 precisa de pull-down/pull-up externo.

// ===== LED indicador de estabilizacao de peso / envio =====
constexpr uint8_t LED_PIN = 27;

// A checagem de estabilidade roda somente dentro do bloco de leitura do HX711
// (que ja e independente do laco rapido do ADS1115), entao nao atrasa a
// amostragem do piezo.
constexpr uint8_t STABILITY_WINDOW_SAMPLES = 8;  // janela de amostras avaliada
constexpr float STABILITY_TOLERANCE_G = 1000.0f; // diferenca maxima aceita na janela (1 kg) para considerar estabilizado
constexpr float MIN_INITIAL_WEIGHT_G = 40000.0f; // minimo de 40 kg para iniciar a sessao de pesagem
constexpr uint32_t SESSION_CONFIRM_DELAY_MS = 2000; // tempo estavel adicional exigido para confirmar a pesagem inicial
constexpr uint32_t BELOW_MIN_STOP_MS = 4000;     // tempo continuo abaixo do minimo inicial para encerrar a leitura e enviar por BT
constexpr uint32_t LED_BLINK_INTERVAL_MS = 250;

// SPI do SD em pinos livres. Em muitos ESP32 DevKit, estes ficam no mesmo lado
// dos GPIOs 16-23; se o boot falhar, mude pinos de strap como GPIO2/GPIO15.
constexpr uint8_t SD_CS_PIN = 5;
constexpr uint8_t SD_SCK_PIN = 4;
constexpr uint8_t SD_MISO_PIN = 2;
constexpr uint8_t SD_MOSI_PIN = 15;
constexpr char LOG_FILE_PATH[] = "/leituras.csv";

constexpr uint8_t ADS_REG_CONVERSION = 0x00;
constexpr uint8_t ADS_REG_CONFIG = 0x01;

// ADS1115 em 860 SPS: uma conversao leva ~1,16 ms.
constexpr uint16_t ADS_OS_SINGLE = 0x8000;
constexpr uint16_t ADS_MODE_SINGLE = 0x0100;
constexpr uint16_t ADS_DR_860SPS = 0x00E0;
constexpr uint16_t ADS_COMP_DISABLE = 0x0003;

// Ganho +/-6.144 V para leitura de sinais ate 5 V.
constexpr uint16_t ADS_PGA_6V144 = 0x0000;
constexpr int32_t ADS_FULL_SCALE_MV = 6144;
constexpr int32_t SIGNAL_ZERO_MV = 2500;

constexpr uint16_t ADS_MUX_SINGLE_ENDED[4] = {
    0x4000, // A0
    0x5000, // A1
    0x6000, // A2
    0x7000  // A3
};

int32_t loadCellOffsets[4] = {0, 0, 0, 0};
uint32_t sampleSeq = 0;
uint32_t lastAdsSampleUs = 0;
uint16_t samplesSinceFlush = 0;
bool sdReady = false;
bool acquisitionStopped = false;
bool bluetoothStarted = false;
bool fileSent = false;
bool btClientReady = false;  // cliente confirmou (READY) que ja esta pronto para receber
BluetoothSerial SerialBT;
SPIClass sdSpi(HSPI);
File logFile;

// Última leitura individual de cada HX711
int32_t hxLastRaw[4] = {0, 0, 0, 0};
float hxLastGrams[4] = {0.0f, 0.0f, 0.0f, 0.0f};
uint8_t hxLastMask = 0;  // sticky: fica em hxConnectedMask apos a 1a leitura de cada celula (usado como flag de validade no CSV)
uint8_t hxFreshMask = 0;  // NAO sticky: leituras novas desde a ultima combinacao das 4 celulas
uint8_t hxConnectedMask = 0x0F;  // celulas que responderam na tara; ajustado em tareLoadCells()

// Estado da deteccao de estabilizacao de peso.
float stabilityBuffer[STABILITY_WINDOW_SAMPLES] = {0.0f};
uint8_t stabilityBufferCount = 0;
uint8_t stabilityBufferIndex = 0;
bool sessionStarted = false;     // pesagem inicial (>= 40 kg, estabilizada) ja ocorreu
bool sessionPending = false;     // primeira estabilizacao detectada, aguardando confirmacao
uint32_t sessionPendingSinceMs = 0;  // instante em que a estabilizacao provisoria comecou
uint32_t belowMinSinceMs = 0;    // instante em que o peso caiu abaixo do minimo (0 = nao esta abaixo no momento)
bool autoStopRequested = false;

// Marcador de evento pendente para ser gravado na proxima linha do CSV.
bool pendingEventFlag = false;
uint8_t pendingEventNumber = 0;
float pendingEventWeight = 0.0f;

// Estado do LED: aceso continuamente enquanto o peso estiver estabilizado;
// pisca continuamente enquanto aguarda/envia o arquivo por Bluetooth.
bool ledBlinkActive = false;
bool ledBlinkState = false;
uint32_t ledBlinkToggleAtMs = 0;

bool writeRegister(uint8_t reg, uint16_t value) {
  Wire.beginTransmission(ADS1115_ADDR);
  Wire.write(reg);
  Wire.write(static_cast<uint8_t>(value >> 8));
  Wire.write(static_cast<uint8_t>(value & 0xFF));
  return Wire.endTransmission() == 0;
}

bool readRegister(uint8_t reg, uint16_t &value) {
  Wire.beginTransmission(ADS1115_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(ADS1115_ADDR, static_cast<uint8_t>(2)) != 2) {
    return false;
  }

  const uint16_t msb = Wire.read();
  const uint16_t lsb = Wire.read();
  value = (msb << 8) | lsb;
  return true;
}

bool readAdcFast(uint8_t channel, int16_t &value) {
  const uint16_t config = ADS_OS_SINGLE |
                          ADS_MUX_SINGLE_ENDED[channel] |
                          ADS_PGA_6V144 |
                          ADS_MODE_SINGLE |
                          ADS_DR_860SPS |
                          ADS_COMP_DISABLE;

  if (!writeRegister(ADS_REG_CONFIG, config)) {
    return false;
  }

  // Um pequeno polling evita esperar mais que o necessario.
  const uint32_t startMicros = micros();
  uint16_t status = 0;
  while (true) {
    if (!readRegister(ADS_REG_CONFIG, status)) {
      return false;
    }

    if ((status & ADS_OS_SINGLE) != 0) {
      break;
    }

    if (micros() - startMicros > 5000) {
      return false;
    }

    delayMicroseconds(1);
  }

  uint16_t raw = 0;
  if (!readRegister(ADS_REG_CONVERSION, raw)) {
    return false;
  }

  value = static_cast<int16_t>(raw);
  return true;
}

int32_t rawToCenteredMillivolts(int16_t raw) {
  const int32_t inputMv = (static_cast<int32_t>(raw) * ADS_FULL_SCALE_MV) / 32768;
  return inputMv - SIGNAL_ZERO_MV;
}

bool ads1115Connected() {
  Wire.beginTransmission(ADS1115_ADDR);
  return Wire.endTransmission() == 0;
}

uint8_t hx711ReadyMask() {
  uint8_t mask = 0;

  for (uint8_t index = 0; index < 4; index++) {
    if (digitalRead(HX711_DOUT_PINS[index]) == LOW) {
      mask |= (1 << index);
    }
  }

  return mask;
}

uint8_t waitHx711Ready(uint32_t timeoutUs) {
  const uint32_t startMicros = micros();
  uint8_t mask = 0;

  do {
    mask = hx711ReadyMask();
    if (mask != 0) {
      return mask;
    }
  } while (micros() - startMicros < timeoutUs);

  return mask;
}

int32_t signExtend24(uint32_t value) {
  if ((value & 0x800000) != 0) {
    value |= 0xFF000000;
  }

  return static_cast<int32_t>(value);
}

uint8_t readHx711All(int32_t values[4]) {
  const uint8_t readyMask = hx711ReadyMask();
  uint32_t raw[4] = {0, 0, 0, 0};

  if (readyMask == 0) {
    return 0;
  }

  noInterrupts();

  for (uint8_t bit = 0; bit < 24; bit++) {
    digitalWrite(HX711_SCK_PIN, HIGH);
    // Reduzido para acelerar - HX711 aguenta SPI mais rápido
    __asm__("nop\nnop\nnop\nnop\nnop");  // ~50 ns

    for (uint8_t index = 0; index < 4; index++) {
      if ((readyMask & (1 << index)) != 0) {
        raw[index] = (raw[index] << 1) | digitalRead(HX711_DOUT_PINS[index]);
      }
    }

    digitalWrite(HX711_SCK_PIN, LOW);
    __asm__("nop\nnop\nnop\nnop\nnop");  // ~50 ns
  }

  // Pulso 25: canal A, ganho 128.
  digitalWrite(HX711_SCK_PIN, HIGH);
  __asm__("nop\nnop\nnop\nnop\nnop");  // ~50 ns
  digitalWrite(HX711_SCK_PIN, LOW);

  interrupts();

  for (uint8_t index = 0; index < 4; index++) {
    if ((readyMask & (1 << index)) != 0) {
      values[index] = signExtend24(raw[index]);
    }
  }

  return readyMask;
}

uint8_t readHx711AllBlocking(int32_t values[4], uint32_t timeoutUs) {
  if (waitHx711Ready(timeoutUs) == 0) {
    return 0;
  }

  return readHx711All(values);
}

void tareLoadCells() {
  int64_t sums[4] = {0, 0, 0, 0};
  uint16_t counts[4] = {0, 0, 0, 0};

  Serial.print("Tarando celulas de carga com ");
  Serial.print(HX711_TARE_SAMPLES);
  Serial.println(" amostras. Deixe sem carga.");

  const uint32_t startMs = millis();
  while (counts[0] < HX711_TARE_SAMPLES ||
         counts[1] < HX711_TARE_SAMPLES ||
         counts[2] < HX711_TARE_SAMPLES ||
         counts[3] < HX711_TARE_SAMPLES) {
    if (millis() - startMs > HX711_TARE_TIMEOUT_MS) {
      // Alguma celula nunca ficou pronta (nao conectada/com defeito). Segue em
      // frente em vez de travar o boot; essa celula fica marcada como ausente.
      Serial.println("Tara: timeout aguardando uma ou mais celulas HX711. Prosseguindo sem elas.");
      break;
    }

    int32_t values[4] = {0, 0, 0, 0};
    const uint8_t okMask = readHx711AllBlocking(values, HX711_READY_TIMEOUT_US);

    for (uint8_t index = 0; index < 4; index++) {
      if ((okMask & (1 << index)) != 0 && counts[index] < HX711_TARE_SAMPLES) {
        sums[index] += values[index];
        counts[index]++;
      }
    }
  }

  hxConnectedMask = 0;
  Serial.print("Offsets HX711: [");
  for (uint8_t index = 0; index < 4; index++) {
    if (index > 0) {
      Serial.print(',');
    }

    if (counts[index] == 0) {
      loadCellOffsets[index] = 0;
      Serial.print("N/D");
      continue;
    }

    hxConnectedMask |= (1 << index);
    loadCellOffsets[index] = static_cast<int32_t>(sums[index] / counts[index]);
    Serial.print(loadCellOffsets[index]);
  }
  Serial.println(']');

  Serial.print("Celulas conectadas: 0b");
  for (int8_t bit = 3; bit >= 0; bit--) {
    Serial.print((hxConnectedMask & (1 << bit)) != 0 ? '1' : '0');
  }
  Serial.println();
}

void startLedBlink() {
  ledBlinkActive = true;
  ledBlinkState = true;
  digitalWrite(LED_PIN, HIGH);
  ledBlinkToggleAtMs = millis() + LED_BLINK_INTERVAL_MS;
}

void stopLed() {
  ledBlinkActive = false;
  digitalWrite(LED_PIN, LOW);
}

// Chamada em toda iteracao do loop; e apenas um par de comparacoes com millis(),
// entao nao interfere na velocidade de amostragem do ADS1115.
void serviceLed() {
  const uint32_t nowMs = millis();

  if (ledBlinkActive && nowMs >= ledBlinkToggleAtMs) {
    ledBlinkState = !ledBlinkState;
    digitalWrite(LED_PIN, ledBlinkState ? HIGH : LOW);
    ledBlinkToggleAtMs = nowMs + LED_BLINK_INTERVAL_MS;
  }
}

// Roda apenas quando uma nova amostra HX711 chega (~10 SPS por celula), dentro
// do bloco que ja e independente do laco rapido do ADS1115. O custo por
// chamada e uma janela fixa de 8 floats, sem alocacao e sem delay().
void updateWeightStability(float totalGrams) {
  stabilityBuffer[stabilityBufferIndex] = totalGrams;
  stabilityBufferIndex = (stabilityBufferIndex + 1) % STABILITY_WINDOW_SAMPLES;
  if (stabilityBufferCount < STABILITY_WINDOW_SAMPLES) {
    stabilityBufferCount++;
  }

  bool stableNow = false;
  if (stabilityBufferCount == STABILITY_WINDOW_SAMPLES) {
    float minV = stabilityBuffer[0];
    float maxV = stabilityBuffer[0];
    for (uint8_t i = 1; i < STABILITY_WINDOW_SAMPLES; i++) {
      if (stabilityBuffer[i] < minV) minV = stabilityBuffer[i];
      if (stabilityBuffer[i] > maxV) maxV = stabilityBuffer[i];
    }
    stableNow = (maxV - minV) <= STABILITY_TOLERANCE_G;
  }

  // LED aceso continuamente enquanto o peso estiver estabilizado (diferenca
  // de ate 1 kg na janela). Nao mexe no LED durante o piscar do envio BT.
  if (!ledBlinkActive) {
    digitalWrite(LED_PIN, stableNow ? HIGH : LOW);
  }

  if (!sessionStarted) {
    // Pesagem inicial: exige peso estabilizado e >= 40 kg, mantido estavel por
    // mais SESSION_CONFIRM_DELAY_MS antes de confirmar. Alguns valores isolados
    // distoam (ruido momentaneo); a reconfirmacao evita iniciar a sessao com
    // base num pico espurio.
    const bool valid = stableNow && totalGrams >= MIN_INITIAL_WEIGHT_G;

    if (!valid) {
      sessionPending = false;
      return;
    }

    if (!sessionPending) {
      sessionPending = true;
      sessionPendingSinceMs = millis();
      Serial.print("Peso inicial estabilizado (provisorio) em ");
      Serial.print(totalGrams, 2);
      Serial.println(" g. Confirmando em 2 s...");
      return;
    }

    if (millis() - sessionPendingSinceMs < SESSION_CONFIRM_DELAY_MS) {
      return;
    }

    sessionStarted = true;
    sessionPending = false;
    // Marca no CSV o instante da estabilizacao inicial (evento 1), usado pelo
    // notebook para recortar a janela de interesse a partir daqui.
    pendingEventNumber = 1;
    pendingEventWeight = totalGrams;
    pendingEventFlag = true;
    Serial.print("Sessao iniciada: peso inicial confirmado em ");
    Serial.print(totalGrams, 2);
    Serial.println(" g");
    return;
  }

  if (totalGrams < MIN_INITIAL_WEIGHT_G) {
    if (belowMinSinceMs == 0) {
      belowMinSinceMs = millis();
    } else if (millis() - belowMinSinceMs >= BELOW_MIN_STOP_MS) {
      Serial.print("Peso abaixo do minimo inicial por mais de ");
      Serial.print(BELOW_MIN_STOP_MS / 1000.0f, 1);
      Serial.println(" s. Encerrando leitura e preparando envio Bluetooth.");
      // Evento 2: gatilho de parada (distinto do evento 1 = estabilizacao inicial).
      pendingEventNumber = 2;
      pendingEventWeight = totalGrams;
      pendingEventFlag = true;
      autoStopRequested = true;
    }
  } else {
    belowMinSinceMs = 0;
  }
}

void writeCsvHeader(Print &out) {
  out.println("seq,t_us,ad0_mv,ad1_mv,ad2_mv,ad3_mv,hx0_g,hx1_g,hx2_g,hx3_g,hx_mask,event,event_weight_g");
}

void printCsvInt(Print &out, int32_t value, bool valid) {
  if (valid) {
    out.print(value);
  }
}

void printCsvFloat(Print &out, float value, bool valid, uint8_t decimals) {
  if (valid) {
    out.print(value, decimals);
  }
}

void writeCsvSample(Print &out,
                    uint32_t seq,
                    uint32_t timestampUs,
                    const int32_t piezoMv[4],
                    uint8_t piezoOkMask,
                    const float loadGrams[4],
                    uint8_t hxOkMask,
                    uint8_t eventNumber,
                    bool eventValid,
                    float eventWeight) {
  out.print(seq);
  out.print(',');
  out.print(timestampUs);

  for (uint8_t index = 0; index < 4; index++) {
    out.print(',');
    printCsvInt(out, piezoMv[index], (piezoOkMask & (1 << index)) != 0);
  }

  for (uint8_t index = 0; index < 4; index++) {
    out.print(',');
    printCsvFloat(out, loadGrams[index], (hxOkMask & (1 << index)) != 0, 2);
  }

  out.print(',');
  out.print(hxOkMask);

  out.print(',');
  printCsvInt(out, eventNumber, eventValid);
  out.print(',');
  printCsvFloat(out, eventWeight, eventValid, 2);
  out.println();
}

bool beginSdLog() {
  sdSpi.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);

  if (!SD.begin(SD_CS_PIN, sdSpi)) {
    Serial.println("SD: ERRO ao iniciar");
    return false;
  }

  SD.remove(LOG_FILE_PATH);
  logFile = SD.open(LOG_FILE_PATH, FILE_WRITE);
  if (!logFile) {
    Serial.println("SD: ERRO ao abrir arquivo de log");
    return false;
  }

  writeCsvHeader(logFile);
  logFile.flush();
  Serial.print("SD: gravando em ");
  Serial.println(LOG_FILE_PATH);
  return true;
}

void stopAcquisition() {
  if (acquisitionStopped) {
    return;
  }

  acquisitionStopped = true;
  if (logFile) {
    logFile.flush();
    logFile.close();
  }

  Serial.println("Aquisicao encerrada. Preparando envio Bluetooth.");
}

void beginBluetoothAfterAcquisition() {
  if (bluetoothStarted) {
    return;
  }

  bluetoothStarted = true;
  if (SerialBT.begin(BLUETOOTH_DEVICE_NAME)) {
    Serial.print("Bluetooth SPP: ");
    Serial.println(BLUETOOTH_DEVICE_NAME);
  } else {
    Serial.println("Bluetooth SPP: ERRO ao iniciar");
  }
}

void sendLogFileOverBluetooth() {
  if (fileSent) {
    return;
  }

  beginBluetoothAfterAcquisition();
  if (!SerialBT.hasClient()) {
    btClientReady = false;
    static uint32_t lastWaitMessageMs = 0;
    const uint32_t nowMs = millis();
    if (nowMs - lastWaitMessageMs > 2000) {
      lastWaitMessageMs = nowMs;
      Serial.println("Aguardando cliente Bluetooth para enviar o CSV.");
    }
    delay(20);
    return;
  }

  if (!btClientReady) {
    // O Windows costuma reportar o link RFCOMM como conectado (hasClient()==true)
    // um instante antes de a porta COM Bluetooth estar de fato vinculada ao
    // processo que le os dados no PC. Sem esta espera, o BEGIN_FILE e o inicio
    // do CSV eram perdidos e o script Python nunca via o arquivo, mesmo com o
    // ESP32 reportando envio concluido. So comeca a transferencia depois que o
    // PC confirma (enviando "READY") que ja esta pronto para receber.
    while (SerialBT.available()) {
      const String line = SerialBT.readStringUntil('\n');
      if (line.indexOf("READY") >= 0) {
        btClientReady = true;
      }
    }

    if (!btClientReady) {
      static uint32_t lastHandshakeMsgMs = 0;
      const uint32_t nowMs = millis();
      if (nowMs - lastHandshakeMsgMs > 1000) {
        lastHandshakeMsgMs = nowMs;
        Serial.println("Aguardando handshake (READY) do cliente Bluetooth.");
      }
      delay(20);
      return;
    }
  }

  File input = SD.open(LOG_FILE_PATH, FILE_READ);
  if (!input) {
    Serial.println("SD: ERRO ao reabrir arquivo para envio");
    SerialBT.println("ERRO: nao foi possivel abrir leituras.csv");
    fileSent = true;
    stopLed();
    return;
  }

  SerialBT.print("BEGIN_FILE:");
  SerialBT.println(LOG_FILE_PATH);

  uint8_t buffer[128];
  bool transferOk = true;
  while (input.available()) {
    const size_t readCount = input.read(buffer, sizeof(buffer));

    // SerialBT.write() pode transmitir menos bytes do que o pedido quando o
    // buffer interno do BT esta cheio; sem este laco os bytes restantes
    // seriam descartados silenciosamente, corrompendo o arquivo recebido.
    size_t written = 0;
    while (written < readCount) {
      if (!SerialBT.hasClient()) {
        transferOk = false;
        break;
      }
      written += SerialBT.write(buffer + written, readCount - written);
    }

    if (!transferOk) {
      break;
    }
    delay(1);
  }

  input.close();

  if (!transferOk) {
    Serial.println("Bluetooth: cliente desconectou durante o envio. Arquivo incompleto.");
    return;  // tenta novamente no proximo cliente que conectar
  }

  SerialBT.println();
  SerialBT.println("END_FILE");
  Serial.println("Arquivo enviado por Bluetooth.");
  fileSent = true;
  stopLed();
}

void setup() {
  Serial.begin(921600);
  delay(500);

  Serial.println();
  Serial.println("ESP32 iniciado");
  Serial.println("Serial: 921600 baud");

  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000);  // Fast Mode: mais tolerante a pull-ups/fiacao de protoboard que 1MHz

  pinMode(HX711_SCK_PIN, OUTPUT);
  digitalWrite(HX711_SCK_PIN, LOW);
  pinMode(STOP_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  // RATE esta ligado ao GND no hardware, mantendo o HX711 em ~10 SPS.
  pinMode(HX711_RATE_PIN, INPUT);
  
  for (uint8_t index = 0; index < 4; index++) {
    pinMode(HX711_DOUT_PINS[index], INPUT);
  }

  Serial.println("I2C: SDA=19 SCL=18 clock=400000");
  Serial.println("HX711: SCK=23 RATE=GND (10 SPS) DOUT=[16,17,21,22]");
  Serial.println("HX711: escalas raw/g=[-49.663677,-52.188339,-53.721973,-53.811661]");
  Serial.print("LED estabilizacao/envio: GPIO");
  Serial.println(LED_PIN);

  if (ads1115Connected()) {
    Serial.println("ADS1115 OK");
  } else {
    Serial.println("ADS1115 ERRO");
  }

  const uint8_t hxReadyAtBoot = waitHx711Ready(HX711_READY_TIMEOUT_US);
  Serial.print("HX711 prontos no boot: 0b");
  for (int8_t bit = 3; bit >= 0; bit--) {
    Serial.print((hxReadyAtBoot & (1 << bit)) != 0 ? '1' : '0');
  }
  Serial.println();

  Serial.println("Nova tara no boot.");
  tareLoadCells();

  Serial.print("LED indica peso estabilizado em tempo real (diferenca <= 1 kg). Aguardando individuo subir na balanca (minimo ");
  Serial.print(MIN_INITIAL_WEIGHT_G / 1000.0f, 1);
  Serial.println(" kg).");

  sdReady = beginSdLog();
  if (!sdReady) {
    Serial.println("Aquisicao sem SD desabilitada. Verifique conexoes do modulo SD.");
  }
}

void loop() {
  serviceLed();

  if (autoStopRequested) {
    autoStopRequested = false;
    stopAcquisition();
    startLedBlink();
  }

  if (acquisitionStopped) {
    sendLogFileOverBluetooth();
    return;
  }

  if (digitalRead(STOP_PIN) == HIGH) {
    stopAcquisition();
    return;
  }

  if (!sdReady || !logFile) {
    delay(100);
    return;
  }

  // ===== Leitura HX711 =====
  // Lê qualquer canal que estiver pronto e envia a leitura individual imediatamente.
  int32_t loadRaw[4] = {0, 0, 0, 0};
  uint8_t hxReadyMask = readHx711All(loadRaw);
  
  if (hxReadyMask != 0) {
    for (uint8_t index = 0; index < 4; index++) {
      if ((hxReadyMask & (1 << index)) != 0) {
        hxLastRaw[index] = loadRaw[index];
        hxLastGrams[index] = static_cast<float>(hxLastRaw[index] - loadCellOffsets[index]) / HX711_RAW_PER_GRAM[index];
        hxLastMask |= (1 << index);
        hxFreshMask |= (1 << index);

      }
    }

    // So recalcula o total (e alimenta a checagem de estabilidade) quando as 4
    // celulas conectadas tiverem entregue uma leitura nova desde a ultima vez.
    // As 4 HX711 rodam de forma assincrona a ~10 SPS cada; sem essa espera, o
    // total era recalculado a cada atualizacao de UMA celula (~40x/s), somando
    // 1 leitura fresca com 3 desatualizadas de ate ~100 ms atras. Esse ruido de
    // alinhamento (nao o peso real) era o que impedia a estabilizacao e podia
    // fazer o total cruzar 40 kg de forma espuria, atrapalhando o gatilho de
    // parada tambem.
    if (hxConnectedMask != 0 && (hxFreshMask & hxConnectedMask) == hxConnectedMask) {
      float totalGrams = 0.0f;
      for (uint8_t index = 0; index < 4; index++) {
        if ((hxConnectedMask & (1 << index)) != 0) {
          totalGrams += hxLastGrams[index];
        }
      }
      updateWeightStability(totalGrams);
      hxFreshMask = 0;
    }
  }

  const uint32_t nowUs = micros();
  if (nowUs - lastAdsSampleUs < ADS_SAMPLE_INTERVAL_US) {
    return;
  }
  lastAdsSampleUs = nowUs;

  // ===== Leitura ADS1115 =====
  // Tenta ler todos os 4 canais ADS1115
  // Envia os dados SOMENTE quando todos os 4 estiverem prontos
  int16_t rawValues[4] = {0, 0, 0, 0};
  int32_t piezoMv[4] = {0, 0, 0, 0};
  uint8_t piezoOkMask = 0;
  
  for (uint8_t channel = 0; channel < 4; channel++) {
    if (readAdcFast(channel, rawValues[channel])) {
      piezoMv[channel] = rawToCenteredMillivolts(rawValues[channel]);
      piezoOkMask |= (1 << channel);
    }
  }
  
  if (piezoOkMask == 0x0F) {
    // Todos os 4 canais ADS1115 prontos
    const uint32_t timestampUs = micros();

    const bool eventValid = pendingEventFlag;
    const uint8_t eventNumber = pendingEventNumber;
    const float eventWeight = pendingEventWeight;
    pendingEventFlag = false;

    writeCsvSample(logFile, sampleSeq++, timestampUs, piezoMv, piezoOkMask, hxLastGrams, hxLastMask,
                   eventNumber, eventValid, eventWeight);
    samplesSinceFlush++;
    if (samplesSinceFlush >= SD_FLUSH_EVERY_SAMPLES) {
      samplesSinceFlush = 0;
      logFile.flush();
    }
  }
}
