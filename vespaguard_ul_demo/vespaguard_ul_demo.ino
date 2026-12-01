// Węzeł przy ulu – WERSJA DO PREZENTACJI: klaśnięcie -> ALARM przez LoRa -> dom -> Telegram.
// Oparty na vespaguard_ul z zipa (ten sam protocol.h i lora_radio.h, więc dom nie wymaga zmian).
// Zmiany względem oryginału:
//   - wykrywanie głośnego dźwięku z mikrofonu I2S (pollDetector), zamiast pustego TODO,
//   - brak przerwy między alarmami: każde klaśnięcie = osobny alarm (zamiast raz na 30 min),
//   - czekanie na ACK 4 s zamiast 2 s (dom bywa zajęty łączeniem z Telegramem),
//   - brak alarmu testowego co minutę.
// Komendy Serial (zakończenie linii "New Line"):
//   alarm        – wyślij alarm ręcznie (plan B na prezentacji)
// Przycisk na płytce Wio-SX1262 (GPIO21) też wysyła alarm.
//   status       – wyślij ramkę STATUS
//   prog <dB>    – próg wykrycia ponad tło, domyślnie 30
//   mic off|on   – wyłącz/włącz wykrywanie z mikrofonu (np. gdy mikrofon daje szum)

#include <Arduino.h>
#include <ESP_I2S.h>

#include "protocol.h"
#include "lora_radio.h"

SX1262 radio = lora::makeModule();
volatile bool rx_flag = false;
void IRAM_ATTR onRx() { rx_flag = true; }

// --- konfiguracja ---
constexpr uint8_t NODE_ID = 1;
constexpr uint32_t STATUS_PERIOD_MS = 60UL * 60 * 1000;   // STATUS co 1 h
constexpr uint32_t ACK_TIMEOUT_MS = 4000;
constexpr int MAX_TRIES = 3;
constexpr uint32_t DUTY_BUDGET_US = 36UL * 1000 * 1000;   // 1% z godziny (limit EU868)
constexpr uint32_t DUTY_WINDOW_MS = 60UL * 60 * 1000;

// --- mikrofon: piny wg faktycznego podłączenia (jak w vespaguard_ul_klasniecie.zip), NIE jak w historia.txt ---
constexpr int MIC_BCLK = D5, MIC_WS = D6, MIC_DOUT = D4;
constexpr uint32_t FS = 16000;
constexpr size_t BLOK = 512;           // 32 ms – klaśnięcie trwa kilkadziesiąt ms
constexpr uint32_t ROZGRZEWKA_MS = 3000;
I2SClass i2s;
int32_t probki[BLOK];
constexpr int PRZYCISK = 21;           // przycisk na płytce Wio-SX1262 (GPIO21, wspólny z diodą XIAO), wciśnięty = LOW
bool mic_on = true;
float prog_db = 30.0;                  // ile dB ponad tło uznajemy za klaśnięcie (klaśnięcie daje ok. +40-50, mowa do ok. +20)
float tlo_db = -1;                     // -1 = jeszcze nie zmierzone
float szczyt_db = 0;
uint32_t ignoruj_do = 0;               // po nadawaniu odrzucamy stare próbki z bufora I2S

// --- stan radia ---
uint8_t seq;
uint32_t window_start = 0, airtime_us = 0;
uint32_t last_status_at = 0;
bool status_sent_once = false;

uint16_t readBatteryMv() { return 3800; }
int16_t readTempC10() { return 0; }

// Czyta jeden blok 32 ms i zwraca poziom w dB (skala względna, jak w kroku 3).
float poziomDb() {
  size_t n = i2s.readBytes((char*)probki, sizeof probki) / 4;
  if (!n) return -1;
  double srednia = 0;
  for (size_t i = 0; i < n; i++) srednia += probki[i] >> 8;  // 24 bity w słowie 32-bitowym
  srednia /= n;
  double suma = 0;
  for (size_t i = 0; i < n; i++) {
    double s = (probki[i] >> 8) - srednia;
    suma += s * s;
  }
  return 20.0 * log10(sqrt(suma / n) + 1.0);
}

// Zwraca true, gdy poziom skoczył o prog_db ponad tło.
bool pollDetector(proto::Alarm& a) {
  float db = poziomDb();
  if (db < 0 || !mic_on) return false;
  if (millis() < ROZGRZEWKA_MS) { tlo_db = db; return false; }
  if (millis() < ignoruj_do) return false;  // pogłos po wysyłce: nie ruszamy tła
  if (tlo_db < 0) tlo_db = db;
  if (db > szczyt_db) szczyt_db = db;

  float ponad = db - tlo_db;
  if (ponad >= prog_db) {
    Serial.printf("[KLASNIECIE] %.0f dB, +%.0f dB ponad tlo -> ALARM\n", db, ponad);
    a.threat = proto::THREAT_HORNET;
    a.confidence_pct = (uint8_t)constrain(50 + (int)(2 * ponad), 50, 99);
    a.hits = 1;
    a.window = 1;
    return true;
  }
  // Tło śledzi powolne zmiany: w dół szybciej (~6 s), w górę bardzo wolno (~30 s),
  // żeby pojedyncze głośne dźwięki i pogłos nie podnosiły go i nie psuły czułości.
  float k = db < tlo_db ? 0.005f : 0.001f;
  tlo_db += k * (db - tlo_db);
  return false;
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
        Serial.printf("  (ACK po %lu ms, RSSI %.0f dBm, SNR %.1f dB)\n",
                      (unsigned long)(millis() - t0), radio.getRSSI(), radio.getSNR());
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
    if (tryOnce(f)) {
      Serial.printf("ACK seq=%u (proba %d)\n", f.seq, i);
      ok = true;
    } else {
      Serial.printf("brak ACK seq=%u (proba %d/%d)\n", f.seq, i, MAX_TRIES);
      delay(random(100, 600));
    }
  }
  ignoruj_do = millis() + 500;  // w trakcie nadawania bufor mikrofonu się przepełnił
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
  } else if (line == "mic off" || line == "mic on") {
    mic_on = line == "mic on";
    Serial.printf("Wykrywanie z mikrofonu: %s\n", mic_on ? "WLACZONE" : "WYLACZONE");
  } else if (line.startsWith("prog ")) {
    prog_db = line.substring(5).toFloat();
    Serial.printf("Prog wykrycia: +%.0f dB ponad tlo\n", prog_db);
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(PRZYCISK, INPUT_PULLUP);
  seq = (uint8_t)esp_random();
  window_start = millis();
  lora::begin(radio, onRx);

  i2s.setPins(MIC_BCLK, MIC_WS, -1, MIC_DOUT);
  if (!i2s.begin(I2S_MODE_STD, FS, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("[mic] blad I2S - sprawdz polaczenia mikrofonu");
    while (true) delay(1000);
  }
  Serial.printf("[mic] start. Klasnij glosno 30-100 cm od mikrofonu (prog +%.0f dB).\n", prog_db);
}

// Zwraca true raz na każde wciśnięcie (z eliminacją drgań styków).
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

void loop() {
  if (przyciskWcisniety()) {
    Serial.println("[PRZYCISK] wcisniety -> ALARM");
    sendAlarm(proto::Alarm{proto::THREAT_HORNET, 100, 1, 1});
  }
  proto::Alarm a;
  if (pollDetector(a)) sendAlarm(a);
  if (!status_sent_once || millis() - last_status_at >= STATUS_PERIOD_MS) sendStatus();
  serialCommands();

  static uint32_t ostatni_raport = 0;
  if (millis() - ostatni_raport >= 2000) {
    ostatni_raport = millis();
    Serial.printf("[mic] tlo %.1f dB, najglosniej %.1f dB (prog +%.0f)%s\n", tlo_db, szczyt_db, prog_db, mic_on ? "" : " [WYLACZONY]");
    szczyt_db = 0;
  }
}
