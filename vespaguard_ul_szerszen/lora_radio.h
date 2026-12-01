// lora_radio.h – obsługa SX1262 na zestawie XIAO ESP32S3 + Wio-SX1262 (złącze B2B).
// MUSI być identyczny w obu szkicach (vespaguard_ul i vespaguard_dom).
#pragma once
#include <RadioLib.h>
#include <SPI.h>

#include "protocol.h"

namespace lora {

// Parametry radia – muszą być takie same na obu węzłach.
constexpr float FREQ_MHZ = 868.1;   // podpasmo 868,0–868,6 MHz: limit 1%, moc do 14 dBm
constexpr float BW_KHZ = 125.0;
constexpr uint8_t SF = 7;
constexpr uint8_t CR = 5;           // 4/5
constexpr uint8_t SYNC_WORD = 0x12; // prywatna sieć
constexpr int8_t POWER_DBM = 14;
constexpr uint16_t PREAMBLE = 8;
constexpr float TCXO_V = 1.8;

// Piny złącza B2B: NSS, DIO1, RESET, BUSY; przełącznik RF na GPIO38; SPI na D8/D9/D10.
inline Module* makeModule() { return new Module(41, 39, 42, 40); }

static void (*g_isr)(void) = nullptr;

inline void begin(SX1262& radio, void (*isr)(void)) {
  g_isr = isr;
  SPI.begin(7, 8, 9);  // SCK, MISO, MOSI
  int st = radio.begin(FREQ_MHZ, BW_KHZ, SF, CR, SYNC_WORD, POWER_DBM, PREAMBLE, TCXO_V);
  Serial.printf("[LoRa] start: %d (0 = OK)\n", st);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.println("[LoRa] blad startu - sprawdz plytke Wio na zlaczu B2B");
    while (true) delay(1000);
  }
  radio.setDio2AsRfSwitch(true);
  radio.setRfSwitchPins(38, RADIOLIB_NC);
  radio.setPacketReceivedAction(g_isr);
  radio.startReceive();
}

// Wysyła ramkę. Zwraca czas nadawania w mikrosekundach (0 = błąd).
// Na czas nadawania odpinamy przerwanie, żeby koniec nadawania nie udawał odebranej ramki.
inline uint32_t send(SX1262& radio, const proto::Frame& f) {
  uint8_t buf[proto::MAX_FRAME];
  size_t n = proto::encode(f, buf, sizeof buf);
  if (!n) return 0;
  radio.clearPacketReceivedAction();
  int st = radio.transmit(buf, n);
  uint32_t air = (st == RADIOLIB_ERR_NONE) ? (uint32_t)radio.getTimeOnAir(n) : 0;
  if (st != RADIOLIB_ERR_NONE) Serial.printf("[LoRa] blad nadawania: %d\n", st);
  if (g_isr) radio.setPacketReceivedAction(g_isr);
  radio.startReceive();
  return air;
}

// Odczytuje odebraną ramkę. false = brak poprawnej ramki (zły CRC, obcy pakiet itp.).
inline bool receive(SX1262& radio, proto::Frame& f) {
  uint8_t buf[64];
  size_t n = radio.getPacketLength();
  if (n == 0 || n > sizeof buf) {
    radio.startReceive();
    return false;
  }
  int st = radio.readData(buf, n);
  radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) return false;
  return proto::decode(buf, n, f);
}

}  // namespace lora
