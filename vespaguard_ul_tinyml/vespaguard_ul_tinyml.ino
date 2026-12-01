// Węzeł przy ulu – wersja z TinyML: klaśnięcie rozpoznaje mała sieć neuronowa (MLP 12-16-8-1),
// a każde zdarzenie dźwiękowe zapisuje się na kartę microSD (jeśli jest).
//
// Jak to działa:
//   mikrofon I2S (16 kHz) -> ramki po 512 próbek (32 ms) -> FFT -> 12 cech (energia, crest,
//   środek widma, płaskość, 6 pasm) -> MLP z clap_model.h (353 wagi, ok. 1,4 kB) -> p(klaśnięcie).
//   p >= prog_p -> ALARM przez LoRa -> dom -> Telegram (dom bez zmian).
//
// Karta SD (CS = D3, SPI wspólne z LoRa na D8/D9/D10): plik /zdarzenia.csv, jeden wiersz na zdarzenie:
//   czas_ms,etykieta,onset_db,p,alarm,c0..c11   (cechy do douczenia modelu na prawdziwych danych)
//
// Komendy Serial (zakończenie linii "New Line"):
//   alarm            – ręczny alarm (plan B)
//   status           – ramka STATUS
//   tryb ml | db     – ml: decyduje model (domyślnie); db: sam poziom głośności (jak wersja demo)
//   prog <0..1>      – próg pewności modelu, domyślnie 0.85
//   progdb <dB>      – próg w trybie db, domyślnie 30
//   etykieta klas|tlo|brak – etykieta zapisywana przy zdarzeniach (zbieranie danych do douczenia)
//   sd               – ponowna próba montowania karty
// Przycisk na płytce Wio-SX1262 (GPIO21) też wysyła alarm.

#include <Arduino.h>
#include <ESP_I2S.h>
#include <SD.h>

#include "protocol.h"
#include "lora_radio.h"
#include "clap_detector.h"

SX1262 radio = lora::makeModule();
volatile bool rx_flag = false;
void IRAM_ATTR onRx() { rx_flag = true; }

// --- konfiguracja ---
constexpr uint8_t NODE_ID = 1;
constexpr uint32_t STATUS_PERIOD_MS = 60UL * 60 * 1000;
constexpr uint32_t ACK_TIMEOUT_MS = 4000;
constexpr int MAX_TRIES = 3;
constexpr uint32_t DUTY_BUDGET_US = 36UL * 1000 * 1000;   // 1% z godziny (EU868)
constexpr uint32_t DUTY_WINDOW_MS = 60UL * 60 * 1000;
constexpr int MIC_BCLK = D5, MIC_WS = D6, MIC_DOUT = D4;  // faktyczne podłączenie (nie jak w historia.txt)
constexpr int MIC_SHIFT = 8;                              // 24 bity -> 16 bitów
constexpr int SD_CS = D3;
constexpr int PRZYCISK = 21;                              // wciśnięty = LOW
constexpr uint32_t ROZGRZEWKA_MS = 3000;

bool tryb_ml = true;
float prog_p = 0.85f;
float prog_db = 30.0f;
String etykieta = "brak";

// --- stan ---
I2SClass i2s;
clap::Detector detector;
int32_t raw[clap::N];
int16_t pcm[clap::N];
uint8_t seq;
uint32_t window_start = 0, airtime_us = 0, last_status_at = 0;
bool status_sent_once = false;
bool sd_ok = false;
uint32_t zdarzen = 0;

uint16_t readBatteryMv() { return 3800; }
int16_t readTempC10() { return (int16_t)(temperatureRead() * 10); }

// --- karta SD ---
void sdMount() {
  sd_ok = SD.begin(SD_CS, SPI, 4000000);
  if (!sd_ok) {
    Serial.println("[SD] brak karty / brak odpowiedzi - zapis wylaczony (reszta dziala)");
    return;
  }
  Serial.printf("[SD] karta OK, %llu MB\n", SD.cardSize() / 1048576ULL);
  if (!SD.exists("/zdarzenia.csv")) {
    File f = SD.open("/zdarzenia.csv", FILE_WRITE);
    if (f) {
      f.println("czas_ms,etykieta,onset_db,p,alarm,c0,c1,c2,c3,c4,c5,c6,c7,c8,c9,c10,c11");
      f.close();
    }
  }
}

void sdLog(float onset, float p, bool alarm, const float* v) {
  char line[256];
  int n = snprintf(line, sizeof line, "%lu,%s,%.1f,%.3f,%d", (unsigned long)millis(), etykieta.c_str(), onset, p, alarm);
  for (int i = 0; i < clap::NF; i++) n += snprintf(line + n, sizeof line - n, ",%.3f", v[i]);
  Serial.printf("[CECHY] %s\n", line);  // to samo na Serial – dane do douczenia także bez karty
  if (!sd_ok) return;
  File f = SD.open("/zdarzenia.csv", FILE_APPEND);
  if (!f) {
    Serial.println("[SD] blad zapisu - wylaczam zapis (komenda 'sd' ponawia)");
    sd_ok = false;
    return;
  }
  f.println(line);
  f.close();
  zdarzen++;
}

// --- detektor ---
bool pollDetector(proto::Alarm& a) {
  size_t n = i2s.readBytes((char*)raw, sizeof raw) / 4;
  if (n < (size_t)clap::N) return false;
  for (int i = 0; i < clap::N; i++) {
    int32_t s = raw[i] >> MIC_SHIFT;
    pcm[i] = s > 32767 ? 32767 : (s < -32768 ? -32768 : s);
  }
  float p = detector.push(pcm);
  if (millis() < ROZGRZEWKA_MS) return false;

  static uint32_t raport = 0;
  if (millis() - raport >= 5000) {
    raport = millis();
    Serial.printf("[mic] tlo %.1f dB | tryb %s, prog %s | SD: %s (%lu zapisow)\n", detector.b,
                  tryb_ml ? "ml" : "db", tryb_ml ? String(prog_p, 2).c_str() : String(prog_db, 0).c_str(),
                  sd_ok ? "OK" : "brak", (unsigned long)zdarzen);
  }

  if (p < 0) return false;  // ramka nie jest kandydatem (za cicho / nie szczyt)
  float onset = detector.lastOnset;
  bool alarm = tryb_ml ? p >= prog_p : onset >= prog_db;
  Serial.printf("[TinyML] zdarzenie +%.0f dB ponad tlo -> p(klasniecie) = %.2f%s\n", onset, p,
                alarm ? "  -> ALARM" : "");
  sdLog(onset, p, alarm, detector.lastV);
  if (!alarm) return false;
  a = proto::Alarm{proto::THREAT_HORNET, (uint8_t)constrain((int)(p * 100), 1, 100), 1, 1};
  return true;
}

// --- radio ---
bool dutyAllows(uint32_t need_us) {
  if (millis() - window_start > DUTY_WINDOW_MS) { window_start = millis(); airtime_us = 0; }
  return airtime_us + need_us <= DUTY_BUDGET_US;
}

bool tryOnce(const proto::Frame& f) {
  uint32_t air = lora::send(radio, f);
  if (!air) return false;
  airtime_us += air;
  rx_flag = false;
  radio.startReceive();
  uint32_t t0 = millis();
  while (millis() - t0 < ACK_TIMEOUT_MS) {
    if (rx_flag) {
      rx_flag = false;
      proto::Frame r;
      if (lora::receive(radio, r) && r.type == proto::ACK && r.node_id == NODE_ID && r.seq == f.seq) {
        Serial.printf("  (ACK po %lu ms, RSSI %.0f dBm, SNR %.1f dB)\n", (unsigned long)(millis() - t0),
                      radio.getRSSI(), radio.getSNR());
        return true;
      }
    }
    delay(2);
  }
  return false;
}

bool sendReliable(const proto::Frame& f) {
  bool ok = false;
  for (int i = 1; i <= MAX_TRIES && !ok; i++) {
    if (!dutyAllows(500000)) {
      Serial.println("Limit 1% czasu nadawania: odkladam wysylke");
      break;
    }
    ok = tryOnce(f);
    Serial.printf("%s seq=%u (proba %d/%d)\n", ok ? "ACK" : "brak ACK", f.seq, i, MAX_TRIES);
    if (!ok) delay(random(100, 600));
  }
  detector = clap::Detector();  // w czasie nadawania mikrofon nie był czytany: zaczynamy od nowa
  return ok;
}

void sendAlarm(const proto::Alarm& a) {
  Serial.printf("[LoRa] wysylam ALARM seq=%u\n", (uint8_t)(seq + 1));
  sendReliable(proto::make(a, NODE_ID, ++seq));
}

void sendStatus() {
  sendReliable(proto::make(proto::Status{readBatteryMv(), proto::PWR_FULL, proto::HIVE_UNKNOWN, readTempC10()},
                           NODE_ID, ++seq));
  last_status_at = millis();
  status_sent_once = true;
}

void serialCommands() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line == "alarm") {
    sendAlarm(proto::Alarm{proto::THREAT_HORNET, 91, 4, 5});
  } else if (line == "status") {
    sendStatus();
  } else if (line == "tryb ml" || line == "tryb db") {
    tryb_ml = line == "tryb ml";
    Serial.printf("Tryb: %s\n", tryb_ml ? "ml (decyduje model)" : "db (sama glosnosc)");
  } else if (line.startsWith("progdb ")) {
    prog_db = line.substring(7).toFloat();
    Serial.printf("Prog db: +%.0f dB\n", prog_db);
  } else if (line.startsWith("prog ")) {
    prog_p = line.substring(5).toFloat();
    Serial.printf("Prog modelu: p >= %.2f\n", prog_p);
  } else if (line.startsWith("etykieta ")) {
    etykieta = line.substring(9);
    Serial.printf("Etykieta zdarzen: %s\n", etykieta.c_str());
  } else if (line == "sd") {
    SD.end();
    sdMount();
    detector = clap::Detector();
  }
}

bool przyciskWcisniety() {
  static bool poprzednio = false;
  static uint32_t zmiana = 0;
  bool teraz = digitalRead(PRZYCISK) == LOW;
  if (teraz != poprzednio && millis() - zmiana > 50) {
    zmiana = millis();
    poprzednio = teraz;
    return teraz;
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(PRZYCISK, INPUT_PULLUP);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);  // karta nie słucha, gdy LoRa używa SPI
  seq = (uint8_t)esp_random();
  window_start = millis();
  lora::begin(radio, onRx);  // uruchamia też SPI (D8/D9/D10)
  sdMount();

  i2s.setPins(MIC_BCLK, MIC_WS, -1, MIC_DOUT);
  if (!i2s.begin(I2S_MODE_STD, clap::FS, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("[mic] blad I2S - sprawdz polaczenia mikrofonu");
    while (true) delay(1000);
  }
  Serial.println("[mic] start (TinyML). Klasnij 30-100 cm od mikrofonu.");
}

void loop() {
  if (przyciskWcisniety()) {
    Serial.println("[PRZYCISK] wcisniety -> ALARM");
    sendAlarm(proto::Alarm{proto::THREAT_HORNET, 100, 1, 1});
  }
  proto::Alarm a;
  if (pollDetector(a)) sendAlarm(a);
  if (!status_sent_once || millis() - last_status_at >= STATUS_PERIOD_MS) sendStatus();
  serialCommands();
}
