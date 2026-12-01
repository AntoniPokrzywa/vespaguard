// protocol.h – wspólny format ramek LoRa dla węzła przy ulu i węzła domowego.
// MUSI być identyczny w obu szkicach (vespaguard_ul i vespaguard_dom).
//
// Ramka (bajty):
//   [0] MAGIC 0xB5   [1] typ   [2] node_id   [3] seq   [4] długość danych
//   [5 .. 5+len-1] dane   [ostatnie 2] CRC16-CCITT (little-endian)
#pragma once
#include <Arduino.h>
#include <string.h>

namespace proto {

constexpr uint8_t MAGIC = 0xB5;

// Typy ramek
constexpr uint8_t TYPE_ALARM = 1;
constexpr uint8_t TYPE_STATUS = 2;
constexpr uint8_t TYPE_HEARTBEAT = 3;
constexpr uint8_t ACK = 4;

// Rodzaj zagrożenia
constexpr uint8_t THREAT_HORNET = 1;
constexpr uint8_t THREAT_OTHER = 2;

// Stan rodziny (wynik modelu 2) – w komendach Serial "stan 0-4"
constexpr uint8_t HIVE_UNKNOWN = 0;
constexpr uint8_t HIVE_OK = 1;
constexpr uint8_t HIVE_QUEENLESS = 2;
constexpr uint8_t HIVE_SWARMING = 3;
constexpr uint8_t HIVE_WEAK = 4;

// Tryb zasilania
constexpr uint8_t PWR_FULL = 0;
constexpr uint8_t PWR_WAKE30S = 1;
constexpr uint8_t PWR_HIBERNATE = 2;

constexpr size_t HEADER = 5;
constexpr size_t MAX_PAYLOAD = 16;
constexpr size_t MAX_FRAME = HEADER + MAX_PAYLOAD + 2;

struct Frame {
  uint8_t type = 0;
  uint8_t node_id = 0;
  uint8_t seq = 0;
  uint8_t len = 0;
  uint8_t payload[MAX_PAYLOAD] = {};
};

struct Alarm {
  uint8_t threat;
  uint8_t confidence_pct;
  uint8_t hits;    // ile okien z wykryciem
  uint8_t window;  // z ilu okien
};

struct Status {
  uint16_t battery_mv;
  uint8_t power_mode;
  uint8_t hive_state;
  int16_t temp_c10;  // temperatura * 10
};

struct Heartbeat {
  uint16_t uptime_h;
};

inline uint16_t crc16(const uint8_t* d, size_t n) {
  uint16_t c = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    c ^= (uint16_t)d[i] << 8;
    for (int b = 0; b < 8; b++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
  }
  return c;
}

// Zamienia ramkę na bajty do wysłania. Zwraca liczbę bajtów albo 0 przy błędzie.
inline size_t encode(const Frame& f, uint8_t* buf, size_t cap) {
  if (f.len > MAX_PAYLOAD) return 0;
  size_t n = HEADER + f.len + 2;
  if (cap < n) return 0;
  buf[0] = MAGIC;
  buf[1] = f.type;
  buf[2] = f.node_id;
  buf[3] = f.seq;
  buf[4] = f.len;
  memcpy(buf + HEADER, f.payload, f.len);
  uint16_t c = crc16(buf, HEADER + f.len);
  buf[HEADER + f.len] = (uint8_t)(c & 0xFF);
  buf[HEADER + f.len + 1] = (uint8_t)(c >> 8);
  return n;
}

// Odczytuje ramkę z bajtów. false = zły magic, długość albo CRC.
inline bool decode(const uint8_t* buf, size_t n, Frame& f) {
  if (n < HEADER + 2 || buf[0] != MAGIC) return false;
  uint8_t len = buf[4];
  if (len > MAX_PAYLOAD || n != HEADER + len + 2) return false;
  uint16_t c = crc16(buf, HEADER + len);
  uint16_t got = (uint16_t)(buf[HEADER + len] | (buf[HEADER + len + 1] << 8));
  if (got != c) return false;
  f.type = buf[1];
  f.node_id = buf[2];
  f.seq = buf[3];
  f.len = len;
  memcpy(f.payload, buf + HEADER, len);
  return true;
}

inline Frame header(uint8_t type, uint8_t node, uint8_t seq, uint8_t len) {
  Frame f;
  f.type = type;
  f.node_id = node;
  f.seq = seq;
  f.len = len;
  return f;
}

inline Frame make(const Alarm& a, uint8_t node, uint8_t seq) {
  Frame f = header(TYPE_ALARM, node, seq, 4);
  f.payload[0] = a.threat;
  f.payload[1] = a.confidence_pct;
  f.payload[2] = a.hits;
  f.payload[3] = a.window;
  return f;
}

inline Frame make(const Status& s, uint8_t node, uint8_t seq) {
  Frame f = header(TYPE_STATUS, node, seq, 6);
  f.payload[0] = (uint8_t)(s.battery_mv & 0xFF);
  f.payload[1] = (uint8_t)(s.battery_mv >> 8);
  f.payload[2] = s.power_mode;
  f.payload[3] = s.hive_state;
  f.payload[4] = (uint8_t)((uint16_t)s.temp_c10 & 0xFF);
  f.payload[5] = (uint8_t)((uint16_t)s.temp_c10 >> 8);
  return f;
}

inline Frame make(const Heartbeat& h, uint8_t node, uint8_t seq) {
  Frame f = header(TYPE_HEARTBEAT, node, seq, 2);
  f.payload[0] = (uint8_t)(h.uptime_h & 0xFF);
  f.payload[1] = (uint8_t)(h.uptime_h >> 8);
  return f;
}

inline Frame makeAck(uint8_t node, uint8_t seq) { return header(ACK, node, seq, 0); }

inline bool parse(const Frame& f, Alarm& a) {
  if (f.type != TYPE_ALARM || f.len != 4) return false;
  a.threat = f.payload[0];
  a.confidence_pct = f.payload[1];
  a.hits = f.payload[2];
  a.window = f.payload[3];
  return true;
}

inline bool parse(const Frame& f, Status& s) {
  if (f.type != TYPE_STATUS || f.len != 6) return false;
  s.battery_mv = (uint16_t)(f.payload[0] | (f.payload[1] << 8));
  s.power_mode = f.payload[2];
  s.hive_state = f.payload[3];
  s.temp_c10 = (int16_t)(uint16_t)(f.payload[4] | (f.payload[5] << 8));
  return true;
}

inline bool parse(const Frame& f, Heartbeat& h) {
  if (f.type != TYPE_HEARTBEAT || f.len != 2) return false;
  h.uptime_h = (uint16_t)(f.payload[0] | (f.payload[1] << 8));
  return true;
}

}  // namespace proto
