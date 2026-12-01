// Węzeł domowy – WERSJA DO PREZENTACJI: LoRa (ul) -> Wi-Fi -> Telegram.
// Oparty na vespaguard_dom z zipa (ten sam protocol.h i lora_radio.h).
// Zmiany względem oryginału:
//   - brak 5-minutowej blokady alarmów: każdy alarm idzie na Telegram,
//   - Telegram działa w osobnym zadaniu (rdzeń 0), więc ACK wychodzi od razu,
//     nawet gdy trwa łączenie z api.telegram.org,
//   - wyraźny log na Serial: [ODEBRANO] ... RSSI/SNR oraz [Telegram] wyslano / blad.
//   - bramka do backendu VespaGuard: każdy węzeł LoRa = ul o ID VG-%04u (węzeł 1 -> VG-0001).
// Wymagana biblioteka: ArduinoJson 7.x, RadioLib 7.x (nie 8.x).

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "protocol.h"
#include "lora_radio.h"
#include "secrets.h"
#include "backend_types.h"

SX1262 radio = lora::makeModule();
volatile bool rx_flag = false;
void IRAM_ATTR onRx() { rx_flag = true; }

// --- konfiguracja ---
constexpr uint32_t HEARTBEAT_TIMEOUT_MS = 90UL * 60 * 1000;
constexpr uint32_t TG_POLL_MS = 5000;
constexpr size_t QUEUE_LEN = 16;
constexpr size_t MSG_LEN = 256;

// --- stan ---
struct HiveSnapshot {
  bool valid = false;
  proto::Status status{};
  uint32_t status_at = 0;
  uint32_t last_rx = 0;
  bool has_seq = false;
  uint8_t last_node = 0, last_seq = 0;
  bool offline_notified = false;
} hive;

uint32_t alarm_count = 0;

// Kolejka wiadomości do Telegrama: pętla LoRa wkłada, zadanie Telegrama wysyła.
struct Msg { char text[MSG_LEN]; };
QueueHandle_t tg_queue;

void enqueue(const String& msg) {
  Serial.println("[do Telegrama] " + msg);
  Msg m;
  strlcpy(m.text, msg.c_str(), sizeof m.text);
  if (xQueueSend(tg_queue, &m, 0) != pdTRUE) {  // pełna: porzuć najstarszą
    Msg old;
    xQueueReceive(tg_queue, &old, 0);
    xQueueSend(tg_queue, &m, 0);
  }
}

// --- Telegram ---
// MVP: setInsecure() pomija weryfikację certyfikatu.
bool tgRequest(const String& method, const String& body, JsonDocument* resp = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(client, String("https://api.telegram.org/bot") + TG_BOT_TOKEN + "/" + method)) return false;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(body);
  bool ok = code == 200;
  if (!ok) Serial.printf("[Telegram] %s -> HTTP %d\n", method.c_str(), code);
  if (ok && resp) ok = !deserializeJson(*resp, http.getString());
  http.end();
  return ok;
}

bool tgSend(const char* text) {
  JsonDocument d;
  d["chat_id"] = TG_CHAT_ID;
  d["text"] = text;
  String body;
  serializeJson(d, body);
  return tgRequest("sendMessage", body);
}

// --- formatowanie wiadomości ---
const char* hiveStateName(uint8_t s) {
  switch (s) {
    case proto::HIVE_OK: return "w normie";
    case proto::HIVE_QUEENLESS: return "podejrzenie braku matki";
    case proto::HIVE_SWARMING: return "możliwe przygotowanie do rójki";
    case proto::HIVE_WEAK: return "słaba kondycja";
    default: return "nieznany";
  }
}
const char* powerModeName(uint8_t m) {
  switch (m) {
    case proto::PWR_FULL: return "pełny nasłuch";
    case proto::PWR_WAKE30S: return "wybudzanie co 30 s";
    case proto::PWR_HIBERNATE: return "hibernacja";
    default: return "?";
  }
}
int batteryPct(uint16_t mv) {
  return constrain((int)((mv - 3300) * 100 / 900), 0, 100);
}

String formatStatus() {
  if (!hive.valid) return "Brak danych ze stanu ula.";
  char b[200];
  uint32_t age_min = (millis() - hive.status_at) / 60000;
  snprintf(b, sizeof b, "Stan ula\nRodzina: %s\nBateria: %d%% (%u mV)\nTryb: %s\nTemp.: %.1f °C\nDane sprzed %u min",
           hiveStateName(hive.status.hive_state), batteryPct(hive.status.battery_mv), hive.status.battery_mv,
           powerModeName(hive.status.power_mode), hive.status.temp_c10 / 10.0, (unsigned)age_min);
  return b;
}

// Odpytuje Telegram o komendy (/status, /help).
void pollTelegram() {
  static uint32_t polled_at = 0;
  static int64_t offset = 0;
  if (millis() - polled_at < TG_POLL_MS) return;
  polled_at = millis();
  JsonDocument req, resp;
  req["offset"] = offset;
  req["timeout"] = 0;
  String body;
  serializeJson(req, body);
  if (!tgRequest("getUpdates", body, &resp)) return;
  for (JsonObject u : resp["result"].as<JsonArray>()) {
    offset = u["update_id"].as<int64_t>() + 1;
    String chat = String(u["message"]["chat"]["id"].as<int64_t>());
    if (chat != TG_CHAT_ID) {
      Serial.println("[Telegram] wiadomosc z obcego czatu, id = " + chat);
      continue;
    }
    String text = u["message"]["text"] | "";
    if (text.startsWith("/status")) enqueue(formatStatus());
    else if (text.startsWith("/start") || text.startsWith("/help")) enqueue("Komendy: /status – stan ula.");
  }
}

// Zadanie na rdzeniu 0: Wi-Fi + Telegram. Blokujące HTTPS nie opóźnia już ACK w pętli LoRa.
void telegramTask(void*) {
  uint32_t backoff_ms = 5000, next_try = 0, wifi_retry = 0;
  bool wifi_reported = false;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      wifi_reported = false;
      if (millis() - wifi_retry > 15000) {
        wifi_retry = millis();
        WiFi.reconnect();
        Serial.println("[WiFi] brak polaczenia, ponawiam...");
      }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    if (!wifi_reported) {
      wifi_reported = true;
      Serial.print("[WiFi] polaczono, IP: ");
      Serial.println(WiFi.localIP());
    }

    Msg m;
    if ((int32_t)(millis() - next_try) >= 0 && xQueuePeek(tg_queue, &m, 0) == pdTRUE) {
      uint32_t t0 = millis();
      if (tgSend(m.text)) {
        xQueueReceive(tg_queue, &m, 0);
        Serial.printf("[Telegram] WYSLANO (%lu ms): %s\n", (unsigned long)(millis() - t0), m.text);
        backoff_ms = 5000;
      } else {
        Serial.printf("[Telegram] blad wysylki, ponowie za %lu s\n", (unsigned long)(backoff_ms / 1000));
        next_try = millis() + backoff_ms;
        backoff_ms = min<uint32_t>(backoff_ms * 2, 60000);
      }
      continue;  // najpierw opróżnij kolejkę, potem odpytuj o komendy
    }
    pollTelegram();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// --- backend VespaGuard (HTTPS + JSON, instrukcja: message.txt) ---
// Dom jest bramką: każdy węzeł LoRa (ul) dostaje w backendzie własne ID "VG-%04u" od numeru węzła,
// np. węzeł 1 -> VG-0001. Rejestracja przy pierwszej ramce (i ponownie po 404), heartbeat co 5 min
// dla węzłów słyszanych w ostatnich 90 min, zdarzenie alert:true od razu po alarmie (ponawiane do skutku),
// alert:false po 10 min bez kolejnego alarmu.
// BACKEND_URL – adres backendu, w secrets.h (nie w repo)
constexpr uint32_t HEALTH_PERIOD_MS = 5UL * 60 * 1000;
constexpr uint32_t ALL_CLEAR_MS = 10UL * 60 * 1000;
constexpr uint8_t SIM_NODE = 99;               // ramki z "sim alarm" nie trafiają do backendu
constexpr uint8_t EXPECTED_NODES[] = {1};      // rejestrowane od razu po starcie

struct NodeInfo {
  bool known = false, registered = false, alert_active = false;
  uint32_t last_rx = 0, last_alarm = 0;
  int rssi = 0, battery = -1;
} nodes[256];

QueueHandle_t b_queue;

String hiveId(uint8_t node) {
  char b[12];
  snprintf(b, sizeof b, "VG-%04u", node);
  return b;
}

void bEnqueue(BKind kind, uint8_t node, bool alert = false) {
  if (node == SIM_NODE) return;
  BReq r{kind, node, alert, 0};
  if (xQueueSend(b_queue, &r, 0) != pdTRUE) Serial.println("[Backend] kolejka pelna, pomijam zadanie");
}

// Zwraca kod HTTP (<0 = błąd połączenia / timeout).
int bPost(const String& path, const String& body) {
  WiFiClientSecure client;
  client.setInsecure();  // MVP: bez weryfikacji certyfikatu (jak przy Telegramie)
  HTTPClient http;
  http.setConnectTimeout(60000);
  http.setTimeout(60000);  // darmowy Render budzi się nawet 30-60 s
  if (!http.begin(client, String(BACKEND_URL) + path)) return -1;
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(body);
  if (code != 201 && code != 409) Serial.printf("[Backend] %s -> HTTP %d %s\n", path.c_str(), code, code > 0 ? http.getString().c_str() : "");
  http.end();
  return code;
}

int bRegister(uint8_t node) {
  JsonDocument d;
  d["id"] = hiveId(node);
  d["name"] = "Ul " + String(node) + " (wezel LoRa " + String(node) + ")";
  String body;
  serializeJson(d, body);
  int code = bPost("/api/hives", body);
  if (code == 201 || code == 409) {  // 409 = już istnieje -> też sukces
    nodes[node].registered = true;
    Serial.printf("[Backend] ul %s zarejestrowany (HTTP %d)\n", hiveId(node).c_str(), code);
  }
  return code;
}

int bSend(const BReq& r) {
  if (r.kind == B_REGISTER) {
    int c = bRegister(r.node);
    return c == 409 ? 201 : c;
  }
  if (!nodes[r.node].registered) {
    int c = bRegister(r.node);
    if (c != 201 && c != 409) return c;
  }
  String path = "/api/hives/" + hiveId(r.node) + (r.kind == B_HEALTH ? "/health" : "/events");
  JsonDocument d;
  if (r.kind == B_HEALTH) {
    d["rssi"] = nodes[r.node].rssi;
    if (nodes[r.node].battery >= 0) d["battery"] = nodes[r.node].battery;
  } else {
    d["alert"] = r.alert;
  }
  String body;
  serializeJson(d, body);
  int code = bPost(path, body);
  if (code == 404) {  // backend stracił dane po restarcie: rejestracja i jedna ponowna próba
    nodes[r.node].registered = false;
    int c = bRegister(r.node);
    if (c != 201 && c != 409) return c;
    code = bPost(path, body);
  }
  if (code == 201) {
    Serial.printf("[Backend] %s %s -> OK\n", hiveId(r.node).c_str(),
                  r.kind == B_HEALTH ? "heartbeat" : (r.alert ? "ZDARZENIE alert:true" : "zdarzenie alert:false"));
  }
  return code;
}

// Zadanie na rdzeniu 0, osobne od Telegrama: wolny backend nie opóźnia powiadomień.
void backendTask(void*) {
  static const uint32_t BACKOFF[] = {5000, 15000, 60000};
  uint32_t last_health = 0, next_try = 0;
  for (uint8_t n : EXPECTED_NODES) bEnqueue(B_REGISTER, n);
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }

    if (millis() - last_health >= HEALTH_PERIOD_MS) {
      last_health = millis();
      for (int n = 0; n < 256; n++)
        if (nodes[n].known && millis() - nodes[n].last_rx < HEARTBEAT_TIMEOUT_MS) bEnqueue(B_HEALTH, n);
    }
    for (int n = 0; n < 256; n++)
      if (nodes[n].alert_active && millis() - nodes[n].last_alarm >= ALL_CLEAR_MS) {
        nodes[n].alert_active = false;
        bEnqueue(B_EVENT, n, false);
      }

    BReq r;
    if ((int32_t)(millis() - next_try) >= 0 && xQueuePeek(b_queue, &r, 0) == pdTRUE) {
      int code = bSend(r);
      bool done = code == 201 || code == 409 || code == 400;  // 400: błąd danych, ponawianie nic nie da
      xQueueReceive(b_queue, &r, 0);
      if (done) {
        next_try = 0;
      } else {
        r.tries++;
        bool keep = (r.kind == B_EVENT && r.alert) || r.tries < 3;  // alert:true ponawiamy do skutku
        uint32_t wait = BACKOFF[min<int>(r.tries - 1, 2)];
        Serial.printf("[Backend] nieudane (proba %u), %s\n", r.tries, keep ? "ponowie" : "porzucam");
        if (keep) xQueueSendToFront(b_queue, &r, 0);
        next_try = millis() + wait;
      }
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// --- obsługa ramek ---
const char* typeName(uint8_t t) {
  switch (t) {
    case proto::TYPE_ALARM: return "ALARM";
    case proto::TYPE_STATUS: return "STATUS";
    case proto::TYPE_HEARTBEAT: return "HEARTBEAT";
    default: return "?";
  }
}

void onFrame(const proto::Frame& f, float rssi, float snr) {
  if (f.type == proto::ACK) return;
  // ACK najpierw, potem wszystko inne – ul czeka na niego tylko kilka sekund.
  delay(30);  // ul musi zdążyć przełączyć się na odbiór
  lora::send(radio, proto::makeAck(f.node_id, f.seq));

  bool dup = hive.has_seq && hive.last_node == f.node_id && hive.last_seq == f.seq;
  Serial.printf("[ODEBRANO] %s od wezla %u seq=%u  RSSI %.0f dBm  SNR %.1f dB%s -> ACK wyslany\n",
                typeName(f.type), f.node_id, f.seq, rssi, snr, dup ? "  (duplikat, pomijam)" : "");
  hive.has_seq = true;
  hive.last_node = f.node_id;
  hive.last_seq = f.seq;
  hive.last_rx = millis();
  NodeInfo& node = nodes[f.node_id];
  node.last_rx = millis();
  node.rssi = (int)lroundf(rssi);
  if (!node.known && f.node_id != SIM_NODE) {
    node.known = true;
    Serial.printf("[Backend] nowy wezel %u -> ID ula %s\n", f.node_id, hiveId(f.node_id).c_str());
    bEnqueue(B_HEALTH, f.node_id);  // pierwszy heartbeat od razu (rejestracja w razie potrzeby)
  }
  if (dup) return;
  if (hive.offline_notified) {
    hive.offline_notified = false;
    enqueue("Węzeł przy ulu znów odpowiada.");
  }

  proto::Alarm a;
  proto::Status s;
  if (proto::parse(f, a)) {
    alarm_count++;
    node.last_alarm = millis();
    node.alert_active = true;
    bEnqueue(B_EVENT, f.node_id, true);
    char b[200];
    snprintf(b, sizeof b, "ALARM #%lu: %s przy ulu %s!\nPewność: %u%%, wykrycia: %u z %u okien.\nSygnał LoRa: %.0f dBm",
             (unsigned long)alarm_count, a.threat == proto::THREAT_HORNET ? "szerszeń" : "zagrożenie",
             hiveId(f.node_id).c_str(),
             a.confidence_pct, a.hits, a.window, rssi);
    enqueue(b);
  } else if (proto::parse(f, s)) {
    hive.valid = true;
    hive.status = s;
    hive.status_at = millis();
    node.battery = batteryPct(s.battery_mv);
    if (batteryPct(s.battery_mv) < 20) enqueue("Uwaga: bateria w ulu poniżej 20%. " + String(batteryPct(s.battery_mv)) + "%");
    if (s.hive_state == proto::HIVE_SWARMING || s.hive_state == proto::HIVE_QUEENLESS) enqueue(formatStatus());
  }
}

void checkWatchdog() {
  if (hive.last_rx && !hive.offline_notified && millis() - hive.last_rx > HEARTBEAT_TIMEOUT_MS) {
    hive.offline_notified = true;
    enqueue("Węzeł przy ulu nie odpowiada od ponad " + String(HEARTBEAT_TIMEOUT_MS / 60000) + " min.");
  }
}

void loraPoll() {
  if (!rx_flag) return;
  rx_flag = false;
  proto::Frame f;
  if (lora::receive(radio, f)) onFrame(f, radio.getRSSI(), radio.getSNR());
  else Serial.println("[LoRa] odebrano pakiet, ale nie nasza ramka (zly magic/CRC)");
}

// Symulator przez Serial: "sim alarm" – udaje alarm z ula (bez radia), do sprawdzenia samego Telegrama.
void serialSim() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  static uint8_t seq = 0;
  if (line == "sim alarm") {
    proto::Frame f = proto::make(proto::Alarm{proto::THREAT_HORNET, 91, 4, 5}, 99, ++seq);
    onFrame(f, 0, 0);
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  tg_queue = xQueueCreate(QUEUE_LEN, sizeof(Msg));
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("[WiFi] lacze z siecia \"%s\"...\n", WIFI_SSID);
  lora::begin(radio, onRx);
  enqueue("Węzeł domowy uruchomiony (wersja demo).");
  xTaskCreatePinnedToCore(telegramTask, "telegram", 16384, nullptr, 1, nullptr, 0);
  b_queue = xQueueCreate(32, sizeof(BReq));
  xTaskCreatePinnedToCore(backendTask, "backend", 16384, nullptr, 1, nullptr, 0);
}

void loop() {
  loraPoll();
  serialSim();
  checkWatchdog();
  delay(2);
}
