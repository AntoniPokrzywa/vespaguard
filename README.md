# VespaGuard

Wykrywanie szerszeni przy ulu: mikrofon + TinyML na XIAO ESP32-S3, alarm przez LoRa do węzła domowego, który wysyła powiadomienie na Telegram i zdarzenie do backendu.

> Pełna dokumentacja techniczna (odtworzenie projektu, odwołania do kodu, rozważane rozwiązania, wkład uczestników): **[DOKUMENTACJA.md](DOKUMENTACJA.md)**.

## 1. Kod
- **Węzeł przy ulu (docelowy):** `vespaguard_ul_szerszen/`
  - `vespaguard_ul_szerszen.ino`, `hornet_detector.h`, `hornet_model.h`, `protocol.h`, `lora_radio.h`
- **Węzeł domowy (bramka):** `vespaguard_dom_demo/`
  - `vespaguard_dom_demo.ino`, `backend_types.h`, `protocol.h`, `lora_radio.h`, `secrets.h`
  - `secrets.h` nie jest w repo: skopiuj `secrets.example.h` jako `secrets.h` i uzupełnij.
- `protocol.h` i `lora_radio.h` muszą być identyczne w obu węzłach.
- **Narzędzia na PC:**
  - `monitor.py`: podgląd obu płytek naraz. Enter wysyła ręczny alarm.
  - `pobierz_sd.py`: ściąga CSV i nagrania z karty przez USB.
  - MAC płytek wpisz w `plytki.json` (szablon: `plytki.example.json`).
- **Model ML (trening i testy):**
  - `ml/hornet/`: trening modelu szerszenia (Python, scikit-learn); generuje `vespaguard_ul_szerszen/hornet_model.h`.
  - `pc_test/`: ten sam model na PC – nasłuch z mikrofonu albo analiza pliku audio.
  - `tools/parity.cpp`: sprawdza, że kod w C na płytce liczy to samo co Python.
- **Dokumentacja:** `docs/model_ml.md` (dane, cechy, architektura, wyniki, ograniczenia), `docs/bilans_energii.md` (pobór prądu, akumulator, panel).

## 2. Jak odpalić
- **Sprzęt:** 2× XIAO ESP32-S3 + Wio-SX1262 (kit, złącze B2B, antena 868 MHz).
- **Środowisko:** Arduino IDE 2 albo `arduino-cli` (u mnie 1.6.0).
  - Pakiet płytek: **esp32 by Espressif 3.3.12**.
  - Biblioteki:
    - **RadioLib 7.8.1** – **nie 8.x**: 8.0.0 zmienia API `setPacketReceivedAction` i kod się nie kompiluje.
    - **ArduinoJson 7.4.3** – tylko dom.
- **Ustawienia płytki:**
  - płytka `XIAO_ESP32S3`;
  - **PSRAM: OPI PSRAM** – potrzebne do nagrań;
  - USB CDC On Boot: Enabled (domyślne) – bez tego nic nie widać na Serial.
- **Konfiguracja:**
  - Dom, plik `secrets.h`: `WIFI_SSID`, `WIFI_PASSWORD`, `TG_BOT_TOKEN`, `TG_CHAT_ID`. WiFi musi być na 2,4 GHz. Na iPhonie włączyć „Maksymalna zgodność”.
  - Ul: `NODE_ID` (domyślnie 1). W backendzie ul dostaje ID `VG-0001`, węzeł 2 to `VG-0002` itd.
- **Wgrywanie:**
```
arduino-cli lib install RadioLib@7.8.1 ArduinoJson@7.4.3
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi vespaguard_ul_szerszen
arduino-cli upload  -p <port> --fqbn esp32:esp32:XIAO_ESP32S3:PSRAM=opi vespaguard_ul_szerszen
```
To samo dla `vespaguard_dom_demo`. Serial 115200, końcówka linii „New Line”.

### Trening modelu (opcjonalnie)
Gotowe wagi są już w `vespaguard_ul_szerszen/hornet_model.h`, więc trening jest potrzebny tylko do douczenia albo zmiany modelu. Potrzebne są Python 3.10+, Git i opcjonalnie ffmpeg (dla mp3).
```
pip install -r ml/requirements.txt
cd ml/hornet
python prepare_data.py          # pobiera nagrania szerszenia (DAFA) do data_raw/ i data_real/
python train.py 3000            # dane treningowe (~10 min)
python fit.py 64,32             # trening -> model.pkl
python evalreal.py model.pkl    # test na nagraniu spoza treningu
python export.py model.pkl ../../vespaguard_ul_szerszen/hornet_model.h
```
Szczegóły: `ml/hornet/README.md` i `docs/model_ml.md`. Test na PC: `python pc_test/vespaguard_pc_test.py` (opis w `pc_test/INSTRUKCJA.txt`).

## 3. Źródła
- Seeed Wiki: XIAO ESP32S3 oraz kit XIAO ESP32S3 & Wio-SX1262 (pinout, piny LoRa).
- RadioLib: github.com/jgromes/RadioLib
- Adafruit ICS-43434 I2S MEMS Microphone (opis pinów).
- Instrukcja backendu: `message.txt` od zespołu (adres backendu podaje się w `secrets.h` jako `BACKEND_URL`).
- Nagrania szerszenia do treningu i testu modelu: github.com/Barrois/Detecteur-ESP32-Cam-Blob-Detector (projekt DAFA).
- scikit-learn (`MLPClassifier`): scikit-learn.org. Pełna lista źródeł modelu i bilansu energii: `docs/`.

## 4. Co rozważaliśmy i dlaczego odpadło
- **LLM na płytce:** za duży i niepotrzebny. Do dźwięku wystarcza mały MLP (TinyML).
- **Wykrywanie po samej głośności (próg dB):**
  - działało, ale reaguje na każde klaśnięcie i stuknięcie;
  - zostało tylko jako wersja demo/zapasowa.
- **Model „klaśnięcie” (12-16-8-1):** model testowy do uruchomienia toru TinyML → LoRa → Telegram; działał poprawnie. Po sprawdzeniu toru zastąpił go docelowy model szerszenia.
- **Mikrofon na D0/D1/D2 (jak w historia.txt):** to nie jest prawdziwe podłączenie, faktycznie są D5/D6/D4.
- **Pierwsza karta SD (8 GB):** działała w komputerze, ale w układzie nie odpowiadała, prawdopodobnie przez zarysowany styk. Wymieniona na kartę 2 GB, która działa.
- **Zasilanie modułu SD z 5V:** odpadło, bo moduł jest opisany jako 3V3.
- **WiFi w węźle przy ulu:** węzeł ma tylko LoRa, więc z backendem i z Telegramem łączy się dom jako bramka.
- **Weryfikacja certyfikatu HTTPS:** na razie `setInsecure()` (MVP), do zrobienia.

## 5. Co konkretnie zrobiliśmy
- LoRa ul → dom z potwierdzeniem ACK:
  - 868,1 MHz, SF7, 14 dBm;
  - ACK wraca w ok. 80 ms;
  - do 3 prób, limit 1% czasu nadawania (EU868).
- Dom: Telegram w osobnym wątku, więc ACK wychodzi od razu. Powiadomienie przychodzi w ok. 1,5 s.
- Model szerszenia (MLP 40-64-32-3) na ESP32-S3: wynik co 1 s, obliczenia ok. 13 ms. Alarm gdy:
  - szerszeń ma p ≥ 0,70 w 3 z 5 ostatnich sekund;
  - szerszeń jest słyszalny w bieżącej sekundzie;
  - od poprzedniego alarmu minęło co najmniej 10 s.
- Testy:
  - syntetyczne pszczoła, szerszeń i szum: wszystkie trzy rozpoznane poprawnie;
  - szerszeń z YouTube: alarm i Telegram doszły.
- Karta SD:
  - CSV z wynikiem co sekundę;
  - nagrania WAV przy wykryciu (8 s przed + 4 s po).
- Backend: dom rejestruje ul, wysyła heartbeat co 5 min i zdarzenia `alert:true` od razu oraz `alert:false` po 10 min ciszy. Odpowiedź 404 → ponowna rejestracja, przy błędach ponawianie z odstępami.
- Przycisk na płytce (GPIO21) i komenda `alarm` jako plan B na pokaz.

### **Schemat końcowy** (XIAO + Wio-SX1262, rozpiska pinów zamiast rysunku):
```
Mikrofon ICS-43434:  3V->3V3, GND->GND, BCLK->D5, LRCL(WS)->D6, DOUT->D4, SEL->GND
Moduł microSD:       3V3->3V3, GND->GND, CLK->D8, MISO->D9, MOSI->D10, CS->D3
LoRa (B2B, wewn.):   NSS=GPIO41, DIO1=39, RST=42, BUSY=40, RF-SW=38, SPI wspólne z SD (D8/D9/D10)
Przycisk:            na płytce Wio-SX1262, GPIO21 (wspólny z LED XIAO)
Wolne:               D0, D1, D2, D7
```
### Druk obudowy
Obudowa B (v2): korpus + pokrywka na jednej płycie 148 × 190 mm (X2D / H2C), plik `obudowa/VespaGuard_obudowy_v2_B.3mf`.
Bambu Studio: Bambu ABS, Shrinkage XY 99,4%, Textured PEI, 4 ścianki, gyroid 15%, brim 5 mm, bez supportów, nie klikać Arrange. Szczegóły: `obudowa/README.md`.

### **Co robi węzeł przy ulu po włączeniu, krok po kroku:**
1. Uruchamia Serial (115200) i czeka 2 s. Ustawia przycisk i pin CS karty SD.
2. Liczy tablice do FFT i modelu.
3. Startuje radio LoRa. Jeśli start się nie uda, zatrzymuje się z komunikatem.
4. Montuje kartę SD:
   - tworzy `/szerszen.csv` z nagłówkiem i folder `/nagrania`;
   - bez karty działa dalej, tylko nic nie zapisuje.
5. Rezerwuje w PSRAM bufor na ostatnie 12 s dźwięku.
6. Startuje mikrofon I2S: 16 kHz, 24 bity.
7. Wysyła ramkę STATUS do domu z ACK. Potem wysyła ją co godzinę.
8. W pętli:
   - czyta po 32 ms dźwięku do bufora nagrań i do modelu;
   - co ok. 1 s liczy cechy (FFT 2048 → 40 cech) i uruchamia MLP, który ocenia: inne / pszczoła / szerszeń;
   - wynik wypisuje na Serial i dopisuje wiersz do CSV.
9. Przy wykryciu szerszenia:
   - zaczyna nagranie;
   - od razu wysyła ALARM przez LoRa: czeka na ACK do 4 s, maks. 3 próby;
   - po 4 s zapisuje `/nagrania/alarm_NNNN.wav`.
10. Cały czas obsługuje przycisk (ręczny alarm) i komendy Serial: `alarm`, `status`, `reset`, `sd`, `nagraj`, `lista`, `pobierz <plik>`, `zrzut`.

### **Co trafia na kartę SD:**
- `/szerszen.csv` – jeden wiersz co ok. 1 s: `czas_ms, p_inne, p_pszczola, p_szerszen, poziom_db, trafienia, alarm`. Rośnie o ok. 130 kB na godzinę.
  - `czas_ms` liczy od włączenia płytki i zeruje się przy restarcie. Nie ma zegara czasu rzeczywistego.
- `/nagrania/alarm_NNNN.wav` – 12 s (8 s przed i 4 s po wykryciu), 16 kHz, mono, 16 bit, ok. 375 kB. Najwyżej jedno na 10 s.
- `/nagrania/reczne_NNNN.wav` – nagranie na żądanie (komenda `nagraj`).
- Pobieranie przez USB bez wyjmowania karty: `python pobierz_sd.py` (pliki lądują na pulpicie w `vespaguard_sd/`).

## Inne katalogi
- `vespaguard_ul_demo/` – wersja zapasowa: alarm po głośności (próg dB) zamiast modelu.
- `vespaguard_ul_tinyml/` – wcześniejszy test z modelem „klaśnięcie”.
- `dzwieki_testowe/` – syntetyczne dźwięki (pszczoła, szerszeń, szum) i skrypt testu `playtest.py`.
- `obudowa/` – model obudowy do druku 3D (3MF) i ustawienia druku.
- `historia.txt` – pierwotny przewodnik montażu (uwaga: piny mikrofonu tam są nieaktualne, obowiązują D5/D6/D4).
