// Wezel przy ulu: DETEKTOR SZERSZENIA (TinyML) -> LoRa -> dom -> Telegram.
// Co ~1 s model ocenia dzwiek: inne / pszczola / szerszen. Alarm idzie, gdy szerszen jest
// w co najmniej 3 z 5 ostatnich okien (to samo pole hits/window co w protokole).
// Pszczoly i inne dzwieki tylko w Serial Monitorze (to nie zagrozenie).
// Mikrofon I2S (ICS-43434): BCLK -> D5, LRCL/WS -> D6, DOUT -> D4, SEL -> GND, 3V -> 3V3, GND -> GND.
// Serial Monitor 115200, zakonczenie linii "New Line". Komendy: status | alarm | reset | sd | nagraj | lista | pobierz <plik> | zrzut. Karta SD: /szerszen.csv + /nagrania/*.wav (8 s przed i 4 s po wykryciu). Przycisk GPIO21 = alarm.
// Pliki modelu: hornet_detector.h + hornet_model.h (trening: train/ w Pythonie). Wezel domowy bez zmian.

#define USE_LORA

#include <Arduino.h>
#include <ESP_I2S.h>
#include <SD.h>

#include "protocol.h"
#include "hornet_detector.h"

#ifdef USE_LORA
#include "lora_radio.h"
SX1262 radio = lora::makeModule();
volatile bool rx_flag = false;
void IRAM_ATTR onRx() { rx_flag = true; }
#endif

// --- konfiguracja ---
constexpr uint8_t NODE_ID = 1;
constexpr uint32_t STATUS_PERIOD_MS = 60UL * 60 * 1000;   // STATUS co 1 h
constexpr uint32_t ALARM_MIN_GAP_MS = 10UL * 1000;        // TEST: najwyzej 1 alarm na 10 s (docelowo 30UL * 60 * 1000)
constexpr uint32_t ACK_TIMEOUT_MS = 4000;                 // dom bywa zajety Telegramem
constexpr int MAX_TRIES = 3;
constexpr uint32_t DUTY_BUDGET_US = 36UL * 1000 * 1000;   // 1% z godziny (EU868)
constexpr uint32_t DUTY_WINDOW_MS = 60UL * 60 * 1000;
constexpr float HORNET_P = 0.70f;                         // okno liczy sie jako "szerszen", gdy p >= 0.70
constexpr int HITS_NEEDED = 3, HISTORY = 5;               // alarm: 3 z 5 ostatnich okien (~5 s)
constexpr bool PRINT_EVERY_WINDOW = true;                 // wypisuj wynik modelu co ~1 s
constexpr int MIC_SHIFT = 8;                              // 24 bity -> 16 bitow
constexpr int PRZYCISK = 21;                              // przycisk na plytce Wio-SX1262, wcisniety = LOW
constexpr int SD_CS = D3;                                 // karta microSD (SPI wspolne z LoRa)
constexpr int REC_PRE_S = 8, REC_POST_S = 4;               // nagranie przy zdarzeniu: 8 s przed + 4 s po
constexpr int REC_SHIFT = 11;                             // nagranie ciszej niz dla modelu (zapas na glosne dzwieki)
constexpr uint32_t REC_LEN = (REC_PRE_S + REC_POST_S) * hornet::FS;

// --- stan ---
uint8_t seq;
uint32_t window_start = 0, airtime_us = 0;
uint32_t last_status_at = 0, last_alarm_ok_at = 0;
bool status_sent_once = false, alarm_sent_once = false;

I2SClass i2s;
hornet::Detector detector;   // globalnie (ok. 50 kB RAM), nie na stosie
int32_t raw[512];
int16_t pcm[512];
float histP[HISTORY] = {0};
int histPos = 0;

bool sd_ok = false;
uint32_t sd_zapisow = 0;

// --- nagrania: bufor kolowy w PSRAM z ostatnimi REC_PRE_S+REC_POST_S sekundami dzwieku ---
int16_t* ring = nullptr;
uint32_t ring_pos = 0, ring_total = 0;
bool rec_pending = false, rec_any = false;
int32_t rec_left = 0;
uint32_t last_rec_ms = 0, rec_num = 0;
const char* rec_reason = "";

// Karta SD: plik /szerszen.csv, jeden wiersz na okno ~1 s: czas, p(inne), p(pszczola), p(szerszen), poziom, trafienia, alarm.
void sdMount() {
  sd_ok = SD.begin(SD_CS, SPI, 4000000);
  if (!sd_ok) { Serial.println("[SD] brak karty - zapis wylaczony (reszta dziala)"); return; }
  Serial.printf("[SD] karta OK, %llu MB, zapis do /szerszen.csv\n", SD.cardSize() / 1048576ULL);
  if (!SD.exists("/szerszen.csv")) {
    File f = SD.open("/szerszen.csv", FILE_WRITE);
    if (f) { f.println("czas_ms,p_inne,p_pszczola,p_szerszen,poziom_db,trafienia,alarm"); f.close(); }
  }
  if (!SD.exists("/nagrania")) SD.mkdir("/nagrania");
}

void sdLog(int hits, bool alarm) {
  if (!sd_ok) return;
  File f = SD.open("/szerszen.csv", FILE_APPEND);
  if (!f) { Serial.println("[SD] blad zapisu - wylaczam zapis (komenda sd ponawia)"); sd_ok = false; return; }
  f.printf("%lu,%.3f,%.3f,%.3f,%.1f,%d,%d\n", (unsigned long)millis(), detector.p[0], detector.p[1], detector.p[2], detector.level, hits, alarm);
  f.close();
  sd_zapisow++;
}

void clearHistory() { for (int i = 0; i < HISTORY; i++) histP[i] = 0; }

void ringPush(const int32_t* r, int n) {
  if (!ring) return;
  for (int i = 0; i < n; i++) {
    int32_t s = r[i] >> REC_SHIFT;
    ring[ring_pos] = s > 32767 ? 32767 : (s < -32768 ? -32768 : s);
    if (++ring_pos == REC_LEN) ring_pos = 0;
  }
  ring_total += n;
  if (rec_pending) rec_left -= n;
}

// Zaczyna nagranie: to, co juz jest w buforze (do REC_PRE_S s przed), plus REC_POST_S s po.
void recTrigger(const char* reason, bool force = false) {
  if (!ring || !sd_ok || rec_pending) return;
  if (!force && rec_any && millis() - last_rec_ms < ALARM_MIN_GAP_MS) return;  // najwyzej 1 nagranie na 10 s
  rec_pending = true;
  rec_left = REC_POST_S * hornet::FS;
  rec_reason = reason;
  Serial.printf("[NAGRANIE] start (%s): %d s przed + %d s po\n", reason, REC_PRE_S, REC_POST_S);
}

void wavHeader(File& f, uint32_t samples) {
  uint32_t data = samples * 2, fs = hornet::FS, br = fs * 2, riff = 36 + data;
  uint16_t fmt = 1, ch = 1, align = 2, bits = 16;
  uint32_t fmt_len = 16;
  f.write((const uint8_t*)"RIFF", 4); f.write((uint8_t*)&riff, 4); f.write((const uint8_t*)"WAVEfmt ", 8);
  f.write((uint8_t*)&fmt_len, 4); f.write((uint8_t*)&fmt, 2); f.write((uint8_t*)&ch, 2);
  f.write((uint8_t*)&fs, 4); f.write((uint8_t*)&br, 4); f.write((uint8_t*)&align, 2); f.write((uint8_t*)&bits, 2);
  f.write((const uint8_t*)"data", 4); f.write((uint8_t*)&data, 4);
}

// Gdy minelo REC_POST_S s od startu: zapis /nagrania/<powod>_NNNN.wav.
void recPoll() {
  if (!rec_pending || rec_left > 0) return;
  rec_pending = false;
  uint32_t n = ring_total < REC_LEN ? ring_total : REC_LEN;
  char name[48];
  do snprintf(name, sizeof name, "/nagrania/%s_%04lu.wav", rec_reason, (unsigned long)++rec_num);
  while (SD.exists(name));
  uint32_t t0 = millis();
  File f = SD.open(name, FILE_WRITE);
  if (!f) { Serial.println("[NAGRANIE] blad zapisu na karte"); return; }
  wavHeader(f, n);
  uint32_t start = (ring_pos + REC_LEN - n) % REC_LEN;
  uint32_t first = min(n, REC_LEN - start);
  f.write((uint8_t*)(ring + start), first * 2);
  if (n > first) f.write((uint8_t*)ring, (n - first) * 2);
  f.close();
  rec_any = true;
  last_rec_ms = millis();
  Serial.printf("[NAGRANIE] zapisano %s (%.1f s, %lu kB, zapis %lu ms)\n", name, n / (float)hornet::FS,
                (unsigned long)(n * 2 / 1024), (unsigned long)(millis() - t0));
  detector.reset();  // w czasie zapisu mikrofon nie byl czytany
  clearHistory();
}

// Wysyla plik z karty przez USB: POCZATEK_PLIKU <rozmiar>, dane, KONIEC_PLIKU.
void sendFile(const String& path) {
  File f = sd_ok ? SD.open(path) : File();
  if (!f || f.isDirectory()) { Serial.println("[SD] brak pliku / karty: " + path); return; }
  Serial.printf("POCZATEK_PLIKU %u\n", (unsigned)f.size());
  uint8_t b[1024];
  while (int n = f.read(b, sizeof b)) Serial.write(b, n);
  f.close();
  Serial.println("KONIEC_PLIKU");
  detector.reset(); clearHistory();
}

void listDir(const char* dir) {
  File d = SD.open(dir);
  if (!d) return;
  for (File f = d.openNextFile(); f; f = d.openNextFile())
    if (!f.isDirectory()) Serial.printf("PLIK %s%s%s %u\n", dir, strcmp(dir, "/") ? "/" : "", f.name(), (unsigned)f.size());
}

// --- TinyML: detektor szerszenia ---
// Kontrakt: wypelnij `a` i zwroc true przy wykryciu.
bool pollDetector(proto::Alarm& a) {
  size_t n = i2s.readBytes((char*)raw, sizeof raw) / 4;   // 512 probek = 32 ms
  if (n < 512) return false;
  ringPush(raw, 512);
  for (int i = 0; i < 512; i++) {
    int32_t s = raw[i] >> MIC_SHIFT;
    pcm[i] = s > 32767 ? 32767 : (s < -32768 ? -32768 : s);
  }
  uint32_t t0 = micros();
  bool ready = detector.push(pcm, 512);
  if (!ready) return false;
  uint32_t us = micros() - t0;

  histP[histPos] = detector.p[2];
  histPos = (histPos + 1) % HISTORY;
  int hits = 0; float sum = 0;
  for (int i = 0; i < HISTORY; i++) if (histP[i] >= HORNET_P) { hits++; sum += histP[i]; }

  if (PRINT_EVERY_WINDOW) {
    int b = detector.best();
    Serial.printf("[TinyML] inne %.2f | pszczola %.2f | szerszen %.2f -> %-8s  (szerszen w %d/%d oknach, poziom %.0f dB, %lu ms) SD:%s\n",
                  detector.p[0], detector.p[1], detector.p[2],
                  detector.p[2] >= HORNET_P ? "SZERSZEN" : hornet::CLASS_NAME[b],
                  hits, HISTORY, detector.level, (unsigned long)(us / 1000), sd_ok ? String(sd_zapisow).c_str() : "brak");
  }
  bool alarm = !(hits < HITS_NEEDED || detector.p[2] < HORNET_P);
  sdLog(hits, alarm);
  if (!alarm) return false;  // alarm tylko, gdy szerszen slychac TERAZ
  Serial.printf("[TinyML] >>> WYKRYTO SZERSZENIA (%d z %d okien) -> alarm\n", hits, HISTORY);
  a = proto::Alarm{proto::THREAT_HORNET, (uint8_t)(sum / hits * 100), (uint8_t)hits, (uint8_t)HISTORY};
  return true;
}

uint16_t readBatteryMv() { return 3800; }
int16_t readTempC10() { return (int16_t)(temperatureRead() * 10); }
uint8_t currentHiveState() { return proto::HIVE_UNKNOWN; }
uint8_t currentPowerMode() { return proto::PWR_FULL; }

// --- radio ---
bool dutyAllows(uint32_t need_us) {
  if (millis() - window_start > DUTY_WINDOW_MS) { window_start = millis(); airtime_us = 0; }
  return airtime_us + need_us <= DUTY_BUDGET_US;
}

#ifdef USE_LORA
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
        Serial.printf("  (ACK po %lu ms, RSSI %.0f dBm, SNR %.1f dB)\n", (unsigned long)(millis() - t0), radio.getRSSI(), radio.getSNR());
        return true;
      }
    }
    delay(2);
  }
  return false;
}
void radioSetup() { lora::begin(radio, onRx); }
#else
bool tryOnce(const proto::Frame& f) { Serial.printf("[sim TX] type=%u seq=%u\n", f.type, f.seq); return true; }
void radioSetup() { Serial.println("USE_LORA wylaczone: tryb symulacji"); }
#endif

bool sendReliable(const proto::Frame& f) {
  for (int i = 1; i <= MAX_TRIES; i++) {
    if (!dutyAllows(500000)) { Serial.println("Limit 1% czasu nadawania: odkladam wysylke"); return false; }
    if (tryOnce(f)) { Serial.printf("ACK seq=%u (proba %d)\n", f.seq, i); return true; }
    Serial.printf("brak ACK seq=%u (proba %d/%d)\n", f.seq, i, MAX_TRIES);
    delay(random(100, 600));
  }
  return false;
}

void sendAlarm(const proto::Alarm& a) {
  uint32_t now = millis();
  if (alarm_sent_once && now - last_alarm_ok_at < ALARM_MIN_GAP_MS) {
    Serial.println("Wykrycie pominiete: za krotko od poprzedniej wysylki");
    return;
  }
  if (sendReliable(proto::make(a, NODE_ID, ++seq))) { alarm_sent_once = true; last_alarm_ok_at = now; }
  detector.reset();   // w czasie nadawania nie czytalismy mikrofonu: zaczynamy od nowa
  clearHistory();
}

void sendStatus(uint16_t mv, uint8_t state) {
  sendReliable(proto::make(proto::Status{mv, currentPowerMode(), state, readTempC10()}, NODE_ID, ++seq));
  last_status_at = millis();
  status_sent_once = true;
  detector.reset();
}

void serialCommands() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line == "alarm") { alarm_sent_once = false; sendAlarm(proto::Alarm{proto::THREAT_HORNET, 91, 4, 5}); }
  else if (line == "status") sendStatus(readBatteryMv(), currentHiveState());
  else if (line == "reset") { detector.reset(); clearHistory(); Serial.println("Detektor wyzerowany"); }
  else if (line == "sd") { SD.end(); sdMount(); detector.reset(); clearHistory(); }
  else if (line == "zrzut") sendFile("/szerszen.csv");
  else if (line.startsWith("pobierz ")) sendFile(line.substring(8));
  else if (line == "lista") {
    if (sd_ok) { listDir("/"); listDir("/nagrania"); }
    Serial.println("KONIEC_LISTY");
  }
  else if (line == "nagraj") recTrigger("reczne", true);
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(PRZYCISK, INPUT_PULLUP);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
  seq = (uint8_t)esp_random();
  window_start = millis();
  detector.begin();
  radioSetup();
  sdMount();
  ring = (int16_t*)ps_calloc(REC_LEN, sizeof(int16_t));
  Serial.printf("[NAGRANIE] bufor %d s w PSRAM: %s\n", REC_PRE_S + REC_POST_S, ring ? "OK" : "BLAD");
  i2s.setPins(D5, D6, -1, D4);  // BCLK=D5, WS=D6, DOUT=D4 (wg schematu)
  if (!i2s.begin(I2S_MODE_STD, hornet::FS, I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT)) {
    Serial.println("[mic] blad I2S - sprawdz polaczenia mikrofonu");
    while (true) delay(1000);
  }
  Serial.println("[mic] start. Detektor szerszenia: wynik co ok. 1 s, alarm przy 3 z 5 okien.");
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

void loop() {
  if (przyciskWcisniety()) {
    Serial.println("[PRZYCISK] wcisniety -> ALARM");
    alarm_sent_once = false;  // przycisk zawsze wysyla
    sendAlarm(proto::Alarm{proto::THREAT_HORNET, 100, 1, 1});
  }
  proto::Alarm a;
  if (pollDetector(a)) {
    recTrigger("alarm");
    sendAlarm(a);
  }
  recPoll();
  if (!status_sent_once || millis() - last_status_at >= STATUS_PERIOD_MS) sendStatus(readBatteryMv(), currentHiveState());
  serialCommands();
}
