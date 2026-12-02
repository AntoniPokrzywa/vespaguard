# VespaGuard – dokumentacja techniczna

System wykrywa szerszenie przy ulu po dźwięku i powiadamia pszczelarza. Węzeł przy ulu nasłuchuje mikrofonem, a mała sieć neuronowa (TinyML) działająca na mikrokontrolerze rozpoznaje dźwięk szerszenia. Alarm idzie radiem LoRa do węzła domowego, który wysyła powiadomienie na Telegram i zapisuje zdarzenie w backendzie aplikacji.

Dokument ma pozwolić osobie spoza zespołu odtworzyć projekt: zbudować sprzęt, skonfigurować środowisko, wgrać oprogramowanie i sprawdzić działanie. Odwołania do kodu prowadzą do konkretnych linii w repozytorium. Na końcu są rozwiązania rozważane i odrzucone, wkład uczestników i źródła.

> Odnośniki do kodu wskazują commit `bcddfb4`, więc numery linii się nie przesuną. Skrót: `UL` = węzeł przy ulu, `DOM` = węzeł domowy.

---

## 1. Architektura

```
 ┌──────────────── węzeł przy ulu (UL) ────────────────┐            ┌───────── węzeł domowy (DOM) ─────────┐
 │ mikrofon I2S ─► bufor 32 ms ─► cechy (FFT) ─► MLP    │   LoRa     │ odbiór ramki ─► ACK                  │
 │ ICS-43434        │                 inne/pszczoła/    │  868 MHz   │      │                               │
 │                  │                 szerszeń          │ ─────────► │      ├─► Telegram (powiadomienie)    │
 │                  ▼                     │             │ ◄───────── │      └─► backend HTTPS (ul, zdarzenia)│
 │ karta microSD: CSV co 1 s + nagranie WAV przy alarmie│    ACK     │            ▲ Wi-Fi 2,4 GHz           │
 └──────────────────────────────────────────────────────┘            └──────────────────────────────────────┘
```

Backend (Cloudflare Workers + D1) przechowuje ule i zdarzenia, a aplikacja mobilna (Expo) je pokazuje.

- **UL** nie ma internetu, ma tylko radio LoRa. Zasięg to kilka km w linii widzenia, a pobór prądu jest mały.
- **DOM** jest bramką: odbiera ramki LoRa i przez Wi-Fi rozmawia z Telegramem oraz backendem.
- Oba węzły korzystają z tego samego protokołu ramek ([`protocol.h`](vespaguard_ul_szerszen/protocol.h)) i tej samej konfiguracji radia ([`lora_radio.h`](vespaguard_ul_szerszen/lora_radio.h)). **Oba pliki muszą być identyczne w obu szkicach.**

---

## 2. Sprzęt

### 2.1 Lista elementów

| Element | Ilość | Uwagi |
|---|---|---|
| Seeed Studio XIAO ESP32-S3 + Wio-SX1262 (kit, złącze B2B) | 2 | jeden do ula, jeden do domu; ESP32-S3 z 8 MB PSRAM |
| Antena 868 MHz (u.FL) | 2 | w zestawie |
| Mikrofon I2S Adafruit ICS-43434 | 1 | tylko UL |
| Moduł czytnika microSD (SPI, zasilanie 3V3) | 1 | tylko UL |
| Karta microSD (FAT32) | 1 | przetestowana karta 2 GB. Uwaga: jedna z kart działała w komputerze, a w trybie SPI nie odpowiadała, patrz [6](#6-rozwiązania-rozważane-i-odrzucone) |
| Płytka stykowa i przewody | – | prototyp |
| Obudowa drukowana 3D | 1 | [`obudowa/`](obudowa/README.md) |

### 2.2 Połączenia (UL)

```
Mikrofon ICS-43434:  3V->3V3, GND->GND, BCLK->D5, LRCL(WS)->D6, DOUT->D4, SEL->GND (kanał lewy)
Moduł microSD:       3V3->3V3, GND->GND, CLK->D8, MISO->D9, MOSI->D10, CS->D3
LoRa (B2B, wewn.):   NSS=GPIO41, DIO1=39, RST=42, BUSY=40, RF-SW=38, SPI na D8/D9/D10 (wspólne z kartą SD)
Przycisk:            na płytce Wio-SX1262, GPIO21 (wspólny z diodą XIAO), wciśnięty = LOW
Wolne piny:          D0, D1, D2, D7
```

- Karta SD i LoRa dzielą magistralę SPI, a rozróżnia je osobny pin CS: D3 dla karty, GPIO41 dla radia.
- Piny radia są w [`lora_radio.h` L22](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h#L22).
- Piny mikrofonu są w [`vespaguard_ul_szerszen.ino` L295](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L283-L302) (`i2s.setPins(D5, D6, -1, D4)`).
- Pierwotny przewodnik montażu [`historia.txt`](historia.txt) podaje dla mikrofonu D0/D1/D2. **To nieaktualne.** Obowiązuje rozpiska powyżej.
- DOM to sam zestaw XIAO + Wio-SX1262 z anteną, bez dodatkowych elementów.

### 2.3 Zasilanie

Szacunkowy bilans energii węzła przy ulu (ok. 5,9 Wh na dobę, akumulator i panel 10 W, obliczenia z kart katalogowych) jest w [`docs/bilans_energii.md`](docs/bilans_energii.md), autor: Jakub Żak.

### 2.4 Obudowa

Obudowa „B” v2 składa się z korpusu i pokrywki, ułożonych na jednej płycie 148 × 190 mm. Model jest w pliku [`obudowa/VespaGuard_obudowy_v2_B.3mf`](obudowa/VespaGuard_obudowy_v2_B.3mf).

Ustawienia druku w Bambu Studio (drukarki X2D / H2C):
- filament Bambu ABS, Shrinkage XY 99,4%;
- płyta Textured PEI;
- 4 ścianki, wypełnienie gyroid 15%, brim 5 mm, bez supportów;
- nie klikać „Arrange”.

Szczegóły są w [`obudowa/README.md`](obudowa/README.md).

---

## 3. Odtworzenie projektu krok po kroku

### 3.1 Środowisko

| Składnik | Wersja (przetestowana) | Uwagi |
|---|---|---|
| Arduino IDE 2 **albo** `arduino-cli` | arduino-cli 1.6.0 | |
| Pakiet płytek *esp32 by Espressif* | **3.3.12** | URL menedżera płytek: `https://espressif.github.io/arduino-esp32/package_esp32_index.json` |
| RadioLib | **7.8.1** | **Nie 8.x.** RadioLib 8.0.0 zmienia API `setPacketReceivedAction`/`clearPacketReceivedAction` i kod się nie kompiluje. |
| ArduinoJson | 7.4.3 | tylko DOM |
| Python 3 + `pyserial` | – | tylko narzędzia na PC (`monitor.py`, `pobierz_sd.py`) |

Ustawienia płytki (Tools):
- **Board:** `XIAO_ESP32S3`
- **PSRAM: `OPI PSRAM`.** Wymagane, bo w PSRAM jest bufor nagrań.
- **USB CDC On Boot: `Enabled`.** To ustawienie domyślne. Przy `Disabled` nic nie pojawia się na porcie szeregowym.

```bash
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install RadioLib@7.8.1 ArduinoJson@7.4.3
```

### 3.2 Konfiguracja

- **DOM:** skopiuj [`secrets.example.h`](vespaguard_dom_demo/secrets.example.h) jako `secrets.h`, w tym samym katalogu, i uzupełnij:
  - `WIFI_SSID` i `WIFI_PASSWORD`. **Sieć musi być w paśmie 2,4 GHz.** Hotspot iPhone'a wymaga opcji „Maksymalna zgodność”.
  - `TG_BOT_TOKEN`: token bota od @BotFather.
  - `TG_CHAT_ID`: id czatu, na który idą powiadomienia.
  - `BACKEND_URL`: adres backendu, bez ukośnika na końcu. Aktualny adres jest w [`app/worker/API.md`](app/worker/API.md) (Cloudflare Workers).


  Plik `secrets.h` jest w `.gitignore` i nie trafia do repozytorium.
- **UL:** `NODE_ID` w [L26](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L26). Każdy ul musi mieć inny numer. W backendzie numer staje się ID ula `VG-%04u`, np. 1 → `VG-0001`.
- **Narzędzia PC:** skopiuj `plytki.example.json` jako `plytki.json` i wpisz adresy MAC płytek. Zobaczysz je w `python -m serial.tools.list_ports -v` w polu `SER=`.

### 3.3 Kompilacja i wgranie

```bash
FQBN=esp32:esp32:XIAO_ESP32S3:PSRAM=opi
arduino-cli compile --fqbn $FQBN vespaguard_ul_szerszen
arduino-cli upload  -p <port_UL>  --fqbn $FQBN vespaguard_ul_szerszen
arduino-cli compile --fqbn $FQBN vespaguard_dom_demo
arduino-cli upload  -p <port_DOM> --fqbn $FQBN vespaguard_dom_demo
```

Port szeregowy działa z prędkością 115200 baud, a komendy trzeba kończyć znakiem nowej linii („New Line”).

### 3.4 Sprawdzenie działania

1. **DOM.** Po włączeniu na porcie szeregowym powinno się pojawić:
   - `[LoRa] start: 0`;
   - `[WiFi] polaczono`;
   - `[Telegram] WYSLANO … Węzeł domowy uruchomiony`;
   - `[Backend] ul VG-0001 zarejestrowany`.
2. **UL.** Po włączeniu powinno się pojawić:
   - `[LoRa] start: 0`;
   - `[SD] karta OK`;
   - `[NAGRANIE] bufor 12 s w PSRAM: OK`;
   - potwierdzenie ramki STATUS: `ACK seq=… (proba 1)`.
3. **Podgląd obu płytek naraz:** `python monitor.py`. Sam Enter wysyła ręczny alarm z UL.
4. **Test wykrywania:** puść nagranie szerszenia, np. z YouTube albo [`dzwieki_testowe/szerszen.wav`](dzwieki_testowe/), 20–50 cm od mikrofonu, przez ok. 5 s. Oczekiwany przebieg:
   - po ok. 3 s pojawia się `>>> WYKRYTO SZERSZENIA`;
   - przychodzi ACK;
   - na Telegramie pojawia się wiadomość „ALARM #n: szerszeń przy ulu VG-0001!”.
5. **Dane z karty:** `python pobierz_sd.py` zapisuje CSV i nagrania WAV w `~/Desktop/vespaguard_sd/`.

### 3.5 Model ML, aplikacja i backend

- **Trening modelu** od nowa albo douczenie na nowych nagraniach: [`ml/hornet/README.md`](ml/hornet/README.md). Wymagania są w [`ml/requirements.txt`](ml/requirements.txt). Wynikiem jest nowy `vespaguard_ul_szerszen/hornet_model.h`.
- **Test modelu na PC** (mikrofon albo plik audio): [`pc_test/INSTRUKCJA.txt`](pc_test/INSTRUKCJA.txt).
- **Zgodność obliczeń C z Pythonem:** [`tools/parity.cpp`](tools/parity.cpp), opis w [`docs/model_ml.md`](docs/model_ml.md).
- **Backend** (Cloudflare Workers + baza D1): [`app/worker/`](app/worker/), API w [`app/worker/API.md`](app/worker/API.md).
- **Aplikacja mobilna** (Expo / React Native): [`app/mobile/`](app/mobile/). Adres API ustawia się w `.env`, szablon jest w `.env.example`.

---

## 4. Implementacja

### 4.1 Protokół radiowy – [`protocol.h`](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h)

- **Ramka:** `MAGIC 0xB5 | typ | węzeł | seq | długość | dane (≤16 B) | CRC16-CCITT` ([L13–L47](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L13-L47)). Jest krótka, żeby zmieścić się w czasie nadawania i limicie 1%.
- **Typy ramek:** `ALARM`, `STATUS`, `HEARTBEAT`, `ACK` ([L16–L19](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L16-L19)).
- **Treść:**
  - alarm: rodzaj zagrożenia, pewność w %, trafienia z okna;
  - status: bateria w mV, tryb zasilania, stan rodziny, temperatura ([L49–L65](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L49-L65)).
- **Funkcje:**
  - CRC: [`crc16` L67](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L67-L75);
  - kodowanie i dekodowanie: [`encode`/`decode` L77–L107](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L77-L107);
  - tworzenie ramek: [`make*`/`makeAck` L118–L145](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L118-L145);
  - odczyt treści: [`parse` L147+](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/protocol.h#L147-L171).
- **Duplikaty:** numer `seq` pozwala DOM odrzucić duplikat, gdy UL ponawia ramkę, bo nie dostał ACK.

### 4.2 Radio LoRa – [`lora_radio.h`](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h)

- **Parametry** ([L12–L19](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h#L12-L19)):
  - 868,1 MHz, BW 125 kHz, SF7, CR 4/5;
  - sync word 0x12 (sieć prywatna);
  - 14 dBm, preambuła 8, TCXO 1,8 V.
- **Pasmo:** podpasmo 868,0–868,6 MHz zgodnie z ETSI EN 300 220 dopuszcza moc 14 dBm (25 mW ERP) przy limicie 1% czasu nadawania.
- **Start radia:** [`begin` L26–L41](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h#L26-L41). DIO2 steruje przełącznikiem RF, a odbiór jest obsługiwany przerwaniem.
- **Wysyłanie:** [`send` L43–L55](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h#L43-L55). Na czas nadawania odpina przerwanie, żeby koniec nadawania nie udawał odebranej ramki. Zwraca czas nadawania, który jest potrzebny do liczenia limitu 1%.
- **Odbiór:** [`receive` L57+](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/lora_radio.h#L57-L70).

### 4.3 Węzeł przy ulu – [`vespaguard_ul_szerszen.ino`](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino)

**Kolejność po włączeniu** ([`setup` L283–L302](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L283-L302)):
1. Serial, przycisk, pin CS karty.
2. Tablice FFT.
3. Radio.
4. Karta SD ([`sdMount` L68](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L68-L77)): tworzy `/szerszen.csv` z nagłówkiem i katalog `/nagrania`. Bez karty węzeł działa dalej, tylko nic nie zapisuje.
5. Bufor nagrań w PSRAM.
6. Mikrofon I2S: 16 kHz, słowo 32-bitowe z 24 bitami danych.
7. Ramka STATUS do DOM, potem co godzinę.

**Pętla** ([`loop` L316–L330](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L316-L330)):
- przycisk;
- detektor;
- zapis nagrania;
- status;
- komendy Serial.

**Detektor szerszenia (TinyML)**

- [`hornet_detector.h`](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/hornet_detector.h) liczy cechy z dźwięku:
  - ramki po 2048 próbek z przesunięciem 1024, okno Hanna;
  - FFT radix-2 z gotowymi tablicami współczynników ([L34](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/hornet_detector.h#L34-L52));
  - widmo uśrednione z 16 ramek, czyli ok. 1 s, daje 64 cechy ([`features` L118–L144](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/hornet_detector.h#L118-L144)).
- Cechy:
  - profil harmoniczności dla częstotliwości podstawowej 85–320 Hz, bo szerszeń brzęczy niżej niż pszczoła ([`comb` L64](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/hornet_detector.h#L64-L73));
  - kształt widma w 12 pasmach;
  - udział pasma 60–2000 Hz;
  - zmienność głośności.
- Klasyfikator: sieć MLP 64-64-32-3 z ReLU i softmax ([`mlp` L81–L90](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/hornet_detector.h#L81-L90)). Daje 3 klasy: inne / pszczoła / szerszeń.
  - Wagi są w [`hornet_model.h`](vespaguard_ul_szerszen/hornet_model.h), ok. 6,3 tys. parametrów typu float.
  - Plik generuje skrypt treningowy [`ml/hornet/export.py`](ml/hornet/export.py) na podstawie modelu wytrenowanego w scikit-learn. Cały proces opisują [4.6](#46-model-ml--trening) i [`docs/model_ml.md`](docs/model_ml.md).
- Obliczenia na ESP32-S3 trwają ok. 13 ms na każdą sekundę dźwięku.
- Kod nie korzysta z żadnych bibliotek ML i liczy dokładnie to samo co skrypt treningowy.

**Decyzja o alarmie** ([`pollDetector` L167–L198](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L167-L198)). Alarm idzie, gdy:
- p(szerszeń) ≥ 0,70 w **3 z 5** ostatnich okien (ok. 5 s);
- szerszeń jest słyszalny **w bieżącym oknie**, żeby nie było spóźnionego alarmu po ucichnięciu;
- minęło co najmniej 10 s od poprzedniego alarmu ([`sendAlarm` L248](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L248-L257)).

Progi są w [L33–L34](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L33-L34).

**Niezawodna wysyłka**
- UL czeka na ACK do 4 s i ponawia maksymalnie 3 razy z losową przerwą ([`tryOnce` L212–L231](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L212-L231), [`sendReliable` L238](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L238-L246)).
- Pilnuje budżetu 1% czasu nadawania, czyli 36 s na godzinę ([`dutyAllows` L206](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L206-L209)).

**Karta SD: dane i nagrania**
- **`/szerszen.csv`:** jeden wiersz co ok. 1 s: `czas_ms, p_inne, p_pszczola, p_szerszen, poziom_db, trafienia, alarm` ([`sdLog` L79](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L79-L86)). Plik rośnie o ok. 130 kB/h. `czas_ms` liczy od włączenia, bo węzeł nie ma zegara czasu rzeczywistego.
- **Nagrania przy wykryciu:**
  - bufor kołowy w PSRAM trzyma ostatnie 12 s dźwięku ([`ringPush` L90](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L90-L99));
  - przy alarmie UL dogrywa 4 s ([`recTrigger` L102](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L102-L109));
  - potem zapisuje `/nagrania/alarm_NNNN.wav` ([`recPoll` L122–L144](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L122-L144), nagłówek WAV w [L111](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L111-L119)).
  - Plik ma 8 s przed i 4 s po wykryciu, 16 kHz, mono, 16 bit, ok. 375 kB. Zapis trwa ok. 1,6 s.
  - Do nagrań idzie mniejsze wzmocnienie niż do modelu (`REC_SHIFT`), żeby głośne dźwięki się nie przesterowały.
- **Pobieranie przez USB bez wyjmowania karty:** komendy `lista` i `pobierz <plik>` ([`sendFile` L147](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L147-L156)). Na PC służy do tego skrypt [`pobierz_sd.py`](pobierz_sd.py).

**Komendy Serial** ([L266–L281](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L266-L281)): `alarm`, `status`, `reset`, `sd`, `nagraj`, `lista`, `pobierz <plik>`, `zrzut`. Przycisk na płytce (GPIO21) też wysyła alarm, co służy jako plan B na pokazie.

### 4.4 Węzeł domowy – [`vespaguard_dom_demo.ino`](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino)

- **Odbiór ramek** ([`onFrame` L327–L375](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L327-L375)):
  - **najpierw ACK**, potem reszta, bo UL czeka tylko kilka sekund;
  - odrzucanie duplikatów po `seq`;
  - przy alarmie: wiadomość na Telegram i zdarzenie do backendu;
  - przy statusie: zapamiętanie baterii i stanu.
- **Telegram** ([`telegramTask` L145–L182](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L145-L182)):
  - osobne zadanie FreeRTOS na rdzeniu 0 z kolejką wiadomości;
  - wysyłka po HTTPS trwa 1–2 s i nie blokuje pętli radiowej, więc ACK nigdy się nie spóźnia;
  - ponawianie z narastającą przerwą;
  - automatyczne ponowne łączenie z Wi-Fi;
  - obsługa komend `/status` i `/help` przez `getUpdates` ([`pollTelegram` L120](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L120-L142)).
- **Backend** ([L184–L315](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L184-L315)). DOM jest bramką dla wszystkich uli i działa według specyfikacji API od zespołu backendu:
  - ID ula to `VG-%04u` od numeru węzła ([`hiveId` L203](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L203-L207));
  - rejestracja: `POST /api/hives`, gdzie 409 też oznacza sukces ([`bRegister` L230](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L230-L242));
  - heartbeat co 5 min z RSSI i baterią, tylko dla uli słyszanych w ostatnich 90 min, żeby martwy ul był w aplikacji „offline”;
  - `alert:true` od razu po alarmie, ponawiany do skutku;
  - `alert:false` po 10 min ciszy;
  - przy 404 ponowna rejestracja i jedna ponowna próba, bo backend może stracić dane po restarcie ([`bSend` L244–L275](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L244-L275));
  - osobne zadanie z timeoutem 60 s, żeby wolna odpowiedź serwera nie blokowała Telegrama (pierwsza wersja backendu na darmowym hostingu usypiała się i budziła 30–60 s) ([`backendTask` L278–L315](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_dom_demo/vespaguard_dom_demo.ino#L278-L315)).
- **Komenda testowa `sim alarm`:** udaje alarm bez radia, żeby sprawdzić sam Telegram. Nie trafia do backendu.

### 4.5 Narzędzia na PC

| Plik | Do czego |
|---|---|
| [`monitor.py`](monitor.py) | podgląd obu płytek w jednym oknie, kolory, automatyczne ponowne łączenie po resecie, Enter = ręczny alarm |
| [`pobierz_sd.py`](pobierz_sd.py) | pobranie CSV i nagrań z karty SD przez USB |
| [`dzwieki_testowe/`](dzwieki_testowe/) | syntetyczne dźwięki (pszczoła ok. 235 Hz, szerszeń ok. 110 Hz, szum) z generatorem `gen.py` i testem `playtest.py` |

### 4.6 Model ML – trening

Autor: Jakub Żak (magyar). Pełny opis danych, cech, architektury, wyników i ograniczeń: [`docs/model_ml.md`](docs/model_ml.md).

- **Dane:**
  - syntetyczne sceny ([`ml/hornet/gen.py`](ml/hornet/gen.py)): szerszeń z f0 95–150 Hz, pszczoły z f0 180–290 Hz, kilkanaście rodzajów tła;
  - symulacja odtwarzania z głośnika, pogłosu pokoju i mikrofonu ESP32;
  - prawdziwe nagrania szerszenia z projektu DAFA.
- **Cechy:** [`ml/hornet/feat.py`](ml/hornet/feat.py) liczy dokładnie to samo co `hornet_detector.h` na płytce.
- **Trening:** MLP 64-64-32-3 w scikit-learn ([`train.py`](ml/hornet/train.py), [`fit.py`](ml/hornet/fit.py)).
- **Testy:**
  - na prawdziwym nagraniu spoza treningu ([`evalreal.py`](ml/hornet/evalreal.py));
  - fałszywe alarmy na długich nagraniach „nie-szerszeń” ([`evalneg.py`](ml/hornet/evalneg.py)).
- **Eksport:** [`export.py`](ml/hornet/export.py) zapisuje wagi do `hornet_model.h` i tworzy wektor testowy.
- **Zgodność:** [`tools/parity.cpp`](tools/parity.cpp) sprawdza, że kod C na płytce daje te same wyniki co Python.
- **Test bez płytki:** [`pc_test/`](pc_test/) uruchamia ten sam model na PC, z mikrofonu albo z pliku.

### 4.7 Backend i aplikacja mobilna

Autor: Antoni Pokrzywa.

- **Backend** ([`app/worker/`](app/worker/)):
  - Cloudflare Workers + baza D1, schemat w [`migrations/`](app/worker/migrations/), logika w [`src/index.js`](app/worker/src/index.js);
  - endpointy dla węzłów (rejestracja, heartbeat, zdarzenia) są otwarte i bez sekretów;
  - odczyt i edycja uli oraz potwierdzanie alarmów wymagają zalogowania;
  - opis API: [`app/worker/API.md`](app/worker/API.md).
- **Węzeł domowy** jest klientem tego API, patrz [4.4](#44-węzeł-domowy--vespaguard_dom_demoino). Backend uznaje ul za offline po 10 min bez danych, więc DOM wysyła heartbeat co 5 min.
- **Aplikacja mobilna** ([`app/mobile/`](app/mobile/)):
  - Expo / React Native: lista uli ze statusem, baterią i sygnałem oraz dziennik wykryć;
  - odświeżanie co 5 s ([`App.js`](app/mobile/App.js), klient API w [`api.js`](app/mobile/api.js)).

---

## 5. Testy i wyniki

| Test | Wynik |
|---|---|
| LoRa UL → DOM, odległość ok. 20 cm | ACK w pierwszej próbie po 77–80 ms, RSSI −7…−29 dBm, SNR ok. 12–13 dB |
| Ręczny alarm → Telegram | wiadomość po ok. 1,2–1,7 s |
| Syntetyczna pszczoła / szerszeń / szum z głośnika | pszczoła: p = 0,99–1,00 (bez alarmu); szerszeń: p = 1,00, alarm po ok. 3 s; szum: „inne” 1,00 (bez alarmu) |
| Szerszeń z YouTube (telefon przy mikrofonie) | p = 0,60–1,00, alarmy dotarły na Telegram; nagranie pszczół rozpoznane jako pszczoła, bez alarmu |
| Alarm → backend | ul `VG-0001` zarejestrowany, heartbeat i zdarzenie `alert:true` zapisane (HTTP 201) |
| Karta SD | CSV zapisywany co sekundę; nagranie 12 s zapisane w 1,6 s i odczytane na PC |

Zasięgu w terenie nie mierzyliśmy. Docelowa odległość to ok. 5 km w linii widzenia. Przy SF7 jest to na granicy możliwości; zapas daje SF9–SF10, kosztem dłuższego czasu nadawania.

---

## 6. Rozwiązania rozważane i odrzucone

| Rozważane | Dlaczego odpadło |
|---|---|
| Duży model językowy (LLM) na mikrokontrolerze | Nie mieści się w pamięci i nie jest potrzebny. Do klasyfikacji dźwięku wystarcza MLP z kilkoma tysiącami wag. |
| Wykrywanie po samej głośności (próg w dB ponad tło) | Działało ([`vespaguard_ul_demo`](vespaguard_ul_demo/)), ale reaguje na każde klaśnięcie i stuknięcie. Zostało jako wersja zapasowa na pokaz. |
| Model „klaśnięcie” (MLP 12-16-8-1, cechy z jednej ramki 32 ms) | Trenowany na danych syntetycznych, dawał alarmy na zwykłe krótkie dźwięki. Służył do testów toru alarmowego ([`vespaguard_ul_tinyml`](vespaguard_ul_tinyml/)), zastąpił go model szerszenia. |
| Wi-Fi w węźle przy ulu | Przy ulu zwykle nie ma Wi-Fi, a Wi-Fi zużywa dużo energii. Węzeł ma tylko LoRa, a DOM jest bramką. |
| Biblioteka RadioLib 8.0.0 | Niezgodne API, zostaje 7.8.1. |
| Ciągłe nagrywanie dźwięku na kartę | 32 kB/s, czyli ok. 2,7 GB na dobę, a do tego ciągłe obciążenie wspólnej z LoRa magistrali SPI. Zamiast tego CSV z wynikami i nagrania tylko przy wykryciu. |
| Brak limitu alarmów (każde wykrycie = wiadomość) | Przy ciągłym buczeniu zalewa Telegram i zjada limit 1%. Zostało najwyżej 1 alarm na 10 s; docelowo planowane 30 min. |
| Zasilanie modułu SD z 5 V | Moduł jest opisany jako 3V3 i nie ma stabilizatora, więc 5 V mogłoby uszkodzić kartę. |
| Wiązanie płytek po numerze portu USB w narzędziach | Numery portów zmieniają się po każdym podłączeniu, więc płytki są rozpoznawane po adresie MAC. |
| Weryfikacja certyfikatu HTTPS | Na razie `setInsecure()` (MVP). Do zrobienia: pakiet certyfikatów głównych. |
| Inne tematy projektu (burza mózgów) | Rozważaliśmy kontrolę jakości wody w stawach hodowlanych, odstraszanie ptaków i czujnik poziomu wody w studni. Wybraliśmy ochronę uli i skonsultowaliśmy pomysł z pszczelarzem (p. Kądziołka). |
| Pułapka zamiast ostrzegania | Na początku rozważana; skupiliśmy się na samym wczesnym ostrzeganiu. |
| Ładowarka Adafruit bq25185 z jednym ogniwem | Tańsza, ale wymagała lutowania, nie miała stabilizowanego 3,3 V i jest dla paneli 5–7 V. Wybraliśmy Waveshare 16120 (panel 18 V, większy akumulator). Starszą wersję Waveshare (D) odrzuciliśmy przez duży pobór w spoczynku. |
| SMS przez modem GSM lub bramkę SMS | Modem w pasiece to większy pobór energii i karta SIM; Telegram jest darmowy i ma gotowe API botów. |
| Platforma ThingsBoard | Zbyt rozbudowana jak na ten projekt; wystarczają Telegram i lekki backend. |
| Backend na darmowym planie Render | Serwer usypiał się i budził nawet minutę; przenieśliśmy go na Cloudflare Workers. |

Rozwiązania rozważane w części ML są opisane szerzej w [`docs/model_ml.md`](docs/model_ml.md#rozważane-rozwiązania-które-odpadły). Są tam m.in.:
- przesyłanie dźwięku przez LoRa;
- CNN w TensorFlow Lite / Edge Impulse;
- publiczne zbiory nagrań z ula;
- ocena stanu rodziny (autoenkoder).

---

## 7. Ograniczenia i dalsze kroki

- **Model** był uczony na jednym prawdziwym nagraniu szerszenia i danych syntetycznych. Szczegóły i plan douczenia: [`docs/model_ml.md`](docs/model_ml.md#ograniczenia).
- **Model był testowany na nagraniach z głośnika,** nie na prawdziwych szerszeniach przy ulu. Nagrania WAV zapisywane przy alarmach posłużą do douczenia modelu.
- **Bateria:** odczyt jest na sztywno (3800 mV, [L200](https://github.com/bilusss/vespaguard/blob/bcddfb4/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L200)). Brakuje pomiaru napięcia i trybów oszczędzania energii.
- **Czas:** brak zegara czasu rzeczywistego w UL, więc CSV ma czas od włączenia.
- **Zasięg:** nie był mierzony w terenie (patrz [5](#5-testy-i-wyniki)).
- **Weryfikacja certyfikatu HTTPS** w DOM jest do zrobienia.

---

## 8. Wkład uczestników

Podział według cotygodniowych podsumowań zespołu (spotkania 1–9, 2.10–2.12.2026) i dokumentacji zespołu `VespaGuard_dokumentacja.pdf`. Każda osoba odpowiadała za jedną główną część systemu, a przy uruchamianiu prototypu (MVP) pracowali wszyscy.

| Osoba | Główna część | Wkład |
|---|---|---|
| Bartosz Łyczak | Kierownik projektu | Organizacja i nadzór nad pracą zespołu, propozycja tematu. Kontakt z pszczelarzem (p. Kądziołka) i spotkanie w pasiece, kontakt z dr. Grochotem. Przegląd gotowych modeli ML do analizy dźwięku z ula. Lutowanie i złożenie prototypu. Projekt interfejsu aplikacji i opis jej funkcji. Prezentacja biznesowa. |
| Mateusz Wątor | Zakupy, uruchomienie sprzętu, dokumentacja | Karta projektu i notatki z burzy mózgów. Lista komponentów, sprawdzenie dostępności i zakupy. Diagram przepływu informacji. Pierwsze podłączenie podzespołów i pomiary, sprawdzenie paneli, kontakt z pszczelarzem. Naprawa mikrofonu (z Łukaszem Bilskim), zapasowa karta SD. Dokumentacja projektu. |
| Jakub Żak | Audio i model ML | Bilans energetyczny ([`docs/bilans_energii.md`](docs/bilans_energii.md)). Przegląd zbiorów danych i plan TinyML. Testy komunikacji LoRa i Telegrama. Model testowy „klaśnięcie”, a potem model szerszenia: dane, cechy, trening, eksport do C, testy na sprzęcie ([`ml/`](ml/), [`pc_test/`](pc_test/), [`tools/`](tools/), [`docs/model_ml.md`](docs/model_ml.md)). |
| Łukasz Bilski | Schemat, druk, integracja firmware | Schemat połączeń w KiCad i jego poprawki. Przegląd zbiorów danych. Druk obudów (prototyp i wersja końcowa). Debugowanie sprzętu: mikrofon (właściwe piny I2S, z Mateuszem Wątorem poprawienie lutu), karta SD. Test toru na modelu „klaśnięcie”. Wdrożenie modelu szerszenia w węźle przy ulu, zapis CSV i nagrań WAV, rozszerzenie komunikacji między płytkami i bramka do backendu. Repozytorium, narzędzia `monitor.py` i `pobierz_sd.py`. |
| Bartłomiej Bieda | Zasilanie i obudowy | Układ ładowania akumulatora i zasilania (panel, Waveshare Solar Power Manager, ogniwa 18650). Projekt obudów 3D z myślą o wodoszczelności i przepuszczaniu dźwięku ([`obudowa/`](obudowa/)). Zabezpieczenie przed wilgocią: lakierowanie, uszczelnienie połączeń i pokrywy. Instrukcja montażu i test wodoszczelności. |
| Antoni Pokrzywa | Komunikacja i aplikacja | Optymalizacja zużycia energii i wybór miejsca montażu przy ulu. Pierwsza wersja komunikacji LoRa między płytkami i powiadomień w Telegramie, połączenie LoRa z modelem, identyfikatory urządzeń. Backend (Cloudflare Workers + D1) i aplikacja do monitorowania uli ([`app/`](app/)), z poprawkami po uwagach prowadzącej (usuwanie alertów, logowanie). |

---

## 9. Źródła

- Seeed Studio XIAO ESP32-S3 – pierwsze kroki, pinout: https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/
- Seeed Studio Wio-SX1262 with XIAO ESP32-S3 kit (piny LoRa na złączu B2B): https://wiki.seeedstudio.com/wio_sx1262_with_xiao_esp32s3_kit/
- Arduino core for ESP32 (Espressif): https://github.com/espressif/arduino-esp32, dokumentacja: https://docs.espressif.com/projects/arduino-esp32/en/latest/
- RadioLib (obsługa SX1262): https://github.com/jgromes/RadioLib
- ArduinoJson: https://arduinojson.org/
- arduino-cli: https://github.com/arduino/arduino-cli
- Mikrofon Adafruit ICS-43434: https://www.adafruit.com/product/6049, karta katalogowa TDK: https://invensense.tdk.com/products/ics-43434/
- ETSI EN 300 220-2 (pasmo 868 MHz, moc i limit czasu nadawania): https://www.etsi.org/deliver/etsi_en/300200_300299/30022002/03.02.01_60/en_30022002v030201p.pdf
- Telegram Bot API: https://core.telegram.org/bots/api
- Bambu Studio (druk obudowy): https://github.com/bambulab/BambuStudio
- API backendu VespaGuard: [`app/worker/API.md`](app/worker/API.md); Cloudflare Workers: https://developers.cloudflare.com/workers/, D1: https://developers.cloudflare.com/d1/
- Expo: https://docs.expo.dev/
- scikit-learn (trening MLP): https://scikit-learn.org/
- Nagrania szerszenia (projekt DAFA): https://github.com/Barrois/Detecteur-ESP32-Cam-Blob-Detector
- Pozostałe źródła części ML (literatura, zbiory danych): [`docs/model_ml.md`](docs/model_ml.md#źródła)
