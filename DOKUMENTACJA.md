# VespaGuard – dokumentacja techniczna

**Zespół:** Bartosz Łyczak, Mateusz Wątor, Jakub Żak, Łukasz Bilski, Bartłomiej Bieda, Antoni Pokrzywa

VespaGuard to urządzenie montowane przy ulu, które nasłuchuje dźwięku przy wylocie i rozpoznaje brzęczenie szerszenia. Po wykryciu wysyła alarm przez radio LoRa do drugiego modułu w domu, a ten powiadamia pszczelarza w Telegramie i zapisuje zdarzenie w aplikacji.

Dokument opisuje, jak zbudować i uruchomić system od zera (rozdz. 3–4), jak działa jego oprogramowanie (rozdz. 5), co sprawdziliśmy w testach (rozdz. 6), jakie rozwiązania rozważaliśmy i odrzuciliśmy (rozdz. 8) oraz kto co zrobił (rozdz. 9). Odnośniki do kodu wskazują konkretne linie w commicie `b9d2888`, więc nie przesuną się przy dalszych zmianach w repozytorium.

## Spis treści

1. [Wstęp](#1-wstęp)
2. [Architektura systemu](#2-architektura-systemu)
3. [Sprzęt](#3-sprzęt)
4. [Odtworzenie projektu krok po kroku](#4-odtworzenie-projektu-krok-po-kroku)
5. [Jak działa oprogramowanie](#5-jak-działa-oprogramowanie)
6. [Testy i wyniki](#6-testy-i-wyniki)
7. [Bilans energetyczny](#7-bilans-energetyczny)
8. [Rozwiązania rozważane i ślepe zaułki](#8-rozwiązania-rozważane-i-ślepe-zaułki)
9. [Wkład członków zespołu](#9-wkład-członków-zespołu)

---

## 1. Wstęp

Szerszenie polują na pszczoły przy wylocie ula. Zawisają przed wejściem i chwytają wracające robotnice, a przy dłuższej presji cała rodzina słabnie. Pszczelarz nie jest stale przy pasiece, więc zwykle dowiaduje się o problemie dopiero wtedy, gdy szkody są już widoczne.

Szerszeń brzęczy wyraźnie niżej niż pszczoła (częstotliwość podstawowa ok. 110–125 Hz, u pszczoły ok. 210–250 Hz) i długo wisi w jednym miejscu, dlatego da się go wykryć akustycznie. Przyjęliśmy następujące założenia:

- w pasiece nie ma Wi-Fi ani prądu, więc węzeł przy ulu zasila panel słoneczny z akumulatorem, a z domem łączy się wyłącznie przez LoRa 868 MHz;
- dźwięk jest rozpoznawany na mikrokontrolerze (TinyML), a przez radio idą tylko kilkunastobajtowe komunikaty;
- powiadomienie ma dotrzeć do pszczelarza w ciągu ok. 2 minut od pojawienia się szerszenia;
- układ składa się z gotowych modułów łączonych przewodami, bez projektowania własnej płytki.

## 2. Architektura systemu

System składa się z trzech części: węzła przy ulu, węzła domowego oraz usług internetowych (Telegram, backend i aplikacja). Rysunek pokazuje przepływ informacji użytkowych (U), kontrolnych (K) i zasilanie (Z). Źródło diagramu: [`docs/przeplyw_danych.drawio`](docs/przeplyw_danych.drawio).

![Przepływ informacji w systemie VespaGuard](docs/przeplyw_danych.png)

Mikrofon przesyła do mikrokontrolera XIAO ciągły strumień próbek przez I2S (U1). Mniej więcej raz na sekundę XIAO liczy cechy widma, uruchamia sieć neuronową i zapisuje wynik na kartę SD (U2). Gdy wykryje szerszenia, wysyła przez moduł SX1262 ramkę ALARM (U3, U4), a raz na godzinę ramkę STATUS. Węzeł domowy od razu odsyła potwierdzenie (K3), a potem przekazuje informację do Telegrama (U6, U7) i do backendu (U8), z którego korzysta aplikacja (U11). Komputer nie bierze udziału w normalnej pracy systemu. Służy do pobierania danych z karty, treningu modelu i wgrywania programu (U9, K6).

| Część | Kod |
|---|---|
| Węzeł przy ulu | [`vespaguard_ul_szerszen/`](vespaguard_ul_szerszen/) |
| Węzeł domowy (bramka) | [`vespaguard_dom_demo/`](vespaguard_dom_demo/) |
| Wspólny protokół i konfiguracja radia | `protocol.h`, `lora_radio.h` – identyczne kopie w obu szkicach |
| Backend (Cloudflare Workers + D1) | [`app/worker/`](app/worker/) |
| Aplikacja (Expo, telefon i przeglądarka) | [`app/mobile/`](app/mobile/) |
| Trening modelu | [`ml/hornet/`](ml/hornet/), opis: [`docs/model_ml.md`](docs/model_ml.md) |
| Narzędzia na PC | [`monitor.py`](monitor.py), [`pobierz_sd.py`](pobierz_sd.py), [`pc_test/`](pc_test/), [`dzwieki_testowe/`](dzwieki_testowe/) |
| Obudowa | [`obudowa/`](obudowa/) |

---

## 3. Sprzęt

### 3.1. Elementy

| Element | Szt. | Uwagi |
|---|---|---|
| Seeed XIAO ESP32-S3 z nakładką Wio-SX1262 (zestaw ze złączem B2B i anteną 868 MHz) | 2 | ESP32-S3 z 8 MB PSRAM; jeden zestaw przy ulu, drugi w domu |
| Mikrofon I2S MEMS Adafruit ICS-43434 | 1 | mikrofon cyfrowy, 24 bity |
| Moduł czytnika microSD (SPI, 3,3 V) i karta microSD | 1 | karta w FAT32 |
| Panel słoneczny 18 V, 10 W | 1 | |
| Waveshare Solar Power Manager (16120) | 1 | ładowarka z MPPT, zabezpieczenia ogniw, wyjścia 5 V i 3,3 V |
| Ogniwa Li-ion 18650 (Samsung 35E) z koszykiem | 3 | połączone równolegle, ok. 10,5 Ah |
| Bezpiecznik z gniazdem | 1 | na przewodzie plusowym akumulatora |
| Złącze magnetyczne z kablem USB | 1 | ładowanie awaryjne bez otwierania obudowy |
| Przewód JST PH2.0, goldpiny, przewody połączeniowe | – | |
| Obudowy drukowane w 3D, dławiki PG7, uszczelki, siatka akustyczna | – | rozdz. 3.4 |
| Ładowarka USB 5 V | 1 | zasilanie węzła domowego |

Elektronika i zasilanie kosztowały łącznie ok. 490 zł. Węzeł domowy to sam zestaw XIAO + Wio-SX1262 z anteną, bez dodatkowych elementów.

### 3.2. Połączenia w węźle przy ulu

Nakładka Wio-SX1262 wpina się w złącze pod płytką XIAO, więc radio nie wymaga przewodów. Karta SD korzysta z tej samej magistrali SPI co radio i ma osobny pin wyboru (CS). XIAO ma tylko jeden pin 3V3 i jeden GND, dlatego zasilanie mikrofonu i karty rozprowadziliśmy przez krótkie odcinki listwy goldpin ze zwartymi pinami.

| Moduł | Pin modułu | Pin XIAO |
|---|---|---|
| Mikrofon ICS-43434 | 3V, GND | 3V3, GND |
| | BCLK / LRCL (WS) / DOUT | D5 / D6 / D4 |
| | SEL | GND (kanał lewy) |
| Moduł microSD | 3V3, GND | 3V3, GND |
| | CLK / MISO / MOSI | D8 / D9 / D10 (wspólne z LoRa) |
| | CS | D3 |
| Wio-SX1262 (złącze B2B) | NSS / DIO1 / RESET / BUSY / przełącznik RF | GPIO 41 / 39 / 42 / 40 / 38 |
| Przycisk na nakładce | – | GPIO21 (wciśnięty = LOW) |
| Wolne | – | D0, D1, D2, D7 |

Piny mikrofonu ustawia [`vespaguard_ul_szerszen.ino:296`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L296), a piny radia [`lora_radio.h:22`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/lora_radio.h#L22). Przewody I2S warto zostawić krótkie, najlepiej do ok. 15 cm. Antena LoRa musi być podłączona przed pierwszym nadawaniem.

### 3.3. Zasilanie

Panel jest podłączony do wejścia SOLAR IN modułu Waveshare, a akumulator do gniazda BAT przewodem PH2.0. XIAO dostaje zasilanie z listwy 3,3 V modułu bezpośrednio na pin 3V3, a mikrofon i karta SD biorą je z tego samego pinu. Moduł ładuje ogniwa z wykorzystaniem MPPT i chroni je przed przeładowaniem, nadmiernym rozładowaniem i zwarciem. Same ogniwa nie mają zabezpieczeń, więc przy koszyku jest bezpiecznik. Węzeł domowy zasila zwykła ładowarka USB.

Przy pierwszym uruchomieniu trzeba pamiętać o kilku rzeczach:

1. Przełącznik MPPT SET na spodzie modułu należy przestawić na 18 V. Fabrycznie jest ustawiony na 6 V i wtedy panel 18 V ładuje słabo.
2. Napięcia ogniw przed włożeniem do koszyka powinny różnić się najwyżej o ok. 0,05 V. W przeciwnym razie po połączeniu ogniwa będą się nawzajem ładować dużym prądem.
3. Polaryzację wtyczki PH2.0 trzeba sprawdzić miernikiem, bo w kupnych przewodach kolory bywają zamienione.
4. Najpierw sprawdzamy sam moduł (na wyjściu powinno być ok. 3,3 V), a dopiero potem podłączamy XIAO. Przed programowaniem płytki przez USB odłączamy zasilanie z modułu.

### 3.4. Obudowy i montaż

Urządzenie przy ulu składa się z dwóch obudów połączonych przewodem zasilającym o długości ok. 1–1,5 m. W obudowie A, montowanej pod panelem, są ogniwa i moduł zasilania. Obudowa B stoi 5–10 cm od wylotu ula i mieści XIAO z radiem, mikrofon i kartę SD. Otwór mikrofonu zasłania siatka akustyczna, która przepuszcza dźwięk, ale zatrzymuje wodę i owady. Dzięki takiemu podziałowi panel może stać w słońcu, a mikrofon przy samym wylocie.

Model obudowy B (korpus i pokrywka na jednej płycie 148 × 190 mm) jest w pliku [`obudowa/VespaGuard_obudowy_v2_B.3mf`](obudowa/VespaGuard_obudowy_v2_B.3mf). Drukowaliśmy z ABS, który lepiej niż PLA znosi słońce i wysoką temperaturę: 4 ścianki, wypełnienie gyroid 15%, brim 5 mm, bez podpór, kompensacja skurczu XY 99,4%. Części są już ułożone na płycie, więc w slicerze nie należy używać automatycznego rozmieszczania. Szczegóły są w [`obudowa/README.md`](obudowa/README.md). Wydruki polakierowaliśmy, przewody wchodzą do obudów przez dławiki PG7, a połączenia i pokrywy są uszczelnione.

Przy montażu warto pamiętać, że:

- panel powinien być zwrócony na południe i pochylony o ok. 30–45°, tak żeby nie zasłaniał go ul ani rośliny;
- antena LoRa powinna stać pionowo, z dala od metalu i akumulatorów;
- przewody najlepiej wprowadzić do dławików od dołu, z pętlą, z której woda skapuje, zamiast spływać do obudowy;
- węzeł domowy najlepiej postawić przy oknie od strony pasieki.

Szczelność sprawdziliśmy prostym testem. Do obu obudów włożyliśmy suchy ręcznik papierowy o masie 4 g i przez 10 minut polewaliśmy zamknięte obudowy silnym strumieniem wody z prysznica. Po teście oba ręczniki nadal ważyły 4 g, więc woda nie dostała się do środka.

---

## 4. Odtworzenie projektu krok po kroku

### 4.1. Środowisko

Pracowaliśmy w Arduino IDE 2, a część kompilacji robiliśmy z linii poleceń przez `arduino-cli` (1.6.0). Używaliśmy pakietu płytek **esp32 od Espressif 3.3.12** oraz bibliotek **RadioLib 7.8.1** i **ArduinoJson 7.4.3** (tylko węzeł domowy). Można użyć innego środowiska, np. PlatformIO, trzeba tylko pamiętać o dwóch rzeczach:

- w ustawieniach płytki `XIAO_ESP32S3` musi być włączona pamięć **PSRAM: OPI PSRAM**, bo korzysta z niej bufor nagrań;
- RadioLib musi być w wersji 7.x – w wersji 8.0 zmieniło się API `setPacketReceivedAction` i kod się nie kompiluje.

Opcja USB CDC On Boot powinna zostać włączona (to ustawienie domyślne), inaczej na porcie szeregowym nic nie widać. Narzędzia na PC wymagają Pythona 3 z pakietem `pyserial`.

```bash
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install RadioLib@7.8.1 ArduinoJson@7.4.3
```

### 4.2. Konfiguracja

- **Węzeł domowy:** skopiuj [`vespaguard_dom_demo/secrets.example.h`](vespaguard_dom_demo/secrets.example.h) jako `secrets.h` w tym samym katalogu i uzupełnij:
  - `WIFI_SSID`, `WIFI_PASSWORD` – sieć musi być w paśmie **2,4 GHz** (w hotspocie iPhone'a trzeba włączyć „Maksymalna zgodność”);
  - `TG_BOT_TOKEN` – token bota, który dostaje się od @BotFather po komendzie `/newbot`;
  - `TG_CHAT_ID` – identyfikator czatu na powiadomienia; najłatwiej go poznać, wysyłając do bota pierwszą wiadomość, bo węzeł wypisuje na porcie szeregowym id nieznanego czatu;
  - `BACKEND_URL` – adres backendu bez ukośnika na końcu, np. `https://vespaguard-api.vespa-guard.workers.dev`.

  Plik `secrets.h` jest w `.gitignore`, więc dane dostępowe nie trafiają do repozytorium.
- **Węzeł przy ulu:** ustaw numer węzła `NODE_ID` ([`vespaguard_ul_szerszen.ino:26`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L26)). Każdy ul musi mieć inny numer. W backendzie numer staje się identyfikatorem ula, np. 1 → `VG-0001`.
- **Narzędzia na PC:** skopiuj `plytki.example.json` jako `plytki.json` i wpisz adresy MAC obu płytek (pole `SER=` w wyniku `python -m serial.tools.list_ports -v`).

### 4.3. Kompilacja i wgranie

```bash
FQBN=esp32:esp32:XIAO_ESP32S3:PSRAM=opi
arduino-cli compile --fqbn $FQBN vespaguard_ul_szerszen
arduino-cli upload  -p <port_ul>  --fqbn $FQBN vespaguard_ul_szerszen
arduino-cli compile --fqbn $FQBN vespaguard_dom_demo
arduino-cli upload  -p <port_dom> --fqbn $FQBN vespaguard_dom_demo
```

Port szeregowy pracuje z prędkością 115200 bit/s, a komendy kończy znak nowej linii. Gotowe wagi modelu są już w `vespaguard_ul_szerszen/hornet_model.h`, więc do samego uruchomienia trening nie jest potrzebny.

### 4.4. Sprawdzenie działania

1. **Węzeł domowy** po włączeniu wypisuje kolejno: `[LoRa] start: 0`, `[WiFi] polaczono`, `[Telegram] WYSLANO … Węzeł domowy uruchomiony` i `[Backend] ul VG-0001 zarejestrowany`. Na Telegram przychodzi wiadomość o uruchomieniu.
2. **Węzeł przy ulu** wypisuje: `[LoRa] start: 0`, `[SD] karta OK`, `[NAGRANIE] bufor 12 s w PSRAM: OK`, a po wysłaniu ramki STATUS `ACK seq=… (proba 1)`. Jeśli karta nie odpowiada, warto sprawdzić jej styki albo spróbować innej karty w FAT32 – u nas działa karta 2 GB.
3. **Podgląd obu płytek naraz:** `python monitor.py` pokazuje logi obu węzłów w dwóch kolorach. Wciśnięcie Enter wysyła ręczny alarm z ula (to samo robi przycisk na nakładce i komenda `alarm`).
4. **Test wykrywania:** odtwórz nagranie szerszenia (np. [`dzwieki_testowe/szerszen.wav`](dzwieki_testowe/)) z głośnika z dobrym basem, 20–50 cm od mikrofonu, przez ok. 5 s. Po ok. 3 s pojawia się `>>> WYKRYTO SZERSZENIA`, przychodzi ACK, a na Telegramie wiadomość „ALARM #n: szerszeń przy ulu VG-0001!”.
5. **Sam Telegram, bez radia:** komenda `sim alarm` na węźle domowym.
6. **Dane z karty:** `python pobierz_sd.py` pobiera przez USB plik CSV i nagrania WAV do katalogu `vespaguard_sd` na pulpicie (wcześniej trzeba zamknąć `monitor.py`, bo oba skrypty używają tego samego portu).

### 4.5. Backend i aplikacja

Gotowy backend działa pod adresem `https://vespaguard-api.vespa-guard.workers.dev`, a aplikacja w przeglądarce pod `https://vespaguard.vespa-guard.workers.dev`. Do korzystania z aplikacji wystarczy założyć w niej konto i dodać ul o identyfikatorze z naklejki (np. `VG-0001`). Opis API jest w [`app/worker/API.md`](app/worker/API.md).

Własną instancję stawia się na koncie Cloudflare (wymagany Node.js):

```bash
cd app/worker
npm install
npx wrangler login
npx wrangler d1 create vespaguard-db   # zwrócone database_id wpisz do wrangler.jsonc
npm run migrate                        # tabele uli, zdarzeń, heartbeatów i kont
npm run deploy

cd ../mobile
npm install
# w pliku .env (szablon .env.example) ustaw EXPO_PUBLIC_API_URL na adres backendu
npx expo start                         # aplikacja na telefonie (Expo Go) albo w przeglądarce
npm run deploy                         # opcjonalnie: wersja webowa na Cloudflare
```

Po zmianie adresu backendu trzeba go też wpisać w `BACKEND_URL` węzła domowego.

### 4.6. Trening modelu

Trening jest potrzebny tylko do douczenia albo zmiany modelu. Wymaga Pythona 3.10+, Gita i opcjonalnie ffmpeg (do plików mp3). Szczegóły są w [`ml/hornet/README.md`](ml/hornet/README.md) i [`docs/model_ml.md`](docs/model_ml.md).

```bash
pip install -r ml/requirements.txt
cd ml/hornet
python prepare_data.py           # pobranie publicznych nagrań szerszenia
python train.py 3000             # 3000 scen na klasę, ok. 10 min
python fit.py 64,32              # trening MLP -> model.pkl
python evalreal.py model.pkl     # test na nagraniu spoza treningu
python evalneg.py model.pkl      # fałszywe alarmy na innych dźwiękach
python export.py model.pkl ../../vespaguard_ul_szerszen/hornet_model.h
cd ../..
g++ -O2 -std=c++17 -o parity tools/parity.cpp && ./parity ml/hornet/test_dafa2.raw
```

Ostatni krok sprawdza, że kod w C liczy to samo co Python (wynik porównuje się z `ml/hornet/test_dafa2_ref.txt`). Ziarna losowości są stałe, więc trening daje powtarzalny wynik. Model można też sprawdzić bez płytki: [`pc_test/vespaguard_pc_test.py`](pc_test/vespaguard_pc_test.py) uruchamia ten sam detektor na komputerze, z mikrofonu albo z pliku audio (opis w [`pc_test/INSTRUKCJA.txt`](pc_test/INSTRUKCJA.txt)).

---

## 5. Jak działa oprogramowanie

### 5.1. Węzeł przy ulu

Po starcie ([`setup()`, `vespaguard_ul_szerszen.ino:283`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L283-L314)) program uruchamia radio, montuje kartę SD ([`sdMount()`, `:68`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L68-L77)), rezerwuje w PSRAM bufor na ostatnie 12 s dźwięku i włącza interfejs I2S z częstotliwością próbkowania 16 kHz. Pętla główna ([`loop()`, `:316`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L316-L330)) działa bez przerwy, bo węzeł nie przechodzi w uśpienie. Co 32 ms odczytuje blok próbek i przekazuje go do detektora oraz do bufora nagrań ([`pollDetector()`, `:167`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L167-L198)). Raz na godzinę wysyła ramkę STATUS ([`sendStatus()`, `:259`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L259-L264)).

**Decyzja o alarmie.** Pojedynczy wynik może być błędny, np. gdy obok przeleci inny owad, dlatego program bierze pod uwagę pięć ostatnich okien. Alarm jest wysyłany, gdy w co najmniej trzech z nich prawdopodobieństwo szerszenia wynosi co najmniej 0,70, szerszeń jest słyszalny w bieżącym oknie i od poprzedniego alarmu minął odstęp `ALARM_MIN_GAP_MS` ([`:28-34`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L28-L34)). Warunek bieżącego okna zapobiega spóźnionym alarmom, gdy szerszeń już odleciał.

```cpp
// vespaguard_ul_szerszen.ino:180-197
histP[histPos] = detector.p[2];
histPos = (histPos + 1) % HISTORY;
int hits = 0; float sum = 0;
for (int i = 0; i < HISTORY; i++) if (histP[i] >= HORNET_P) { hits++; sum += histP[i]; }
...
bool alarm = !(hits < HITS_NEEDED || detector.p[2] < HORNET_P);
sdLog(hits, alarm);
if (!alarm) return false;  // alarm tylko, gdy szerszen slychac TERAZ
a = proto::Alarm{proto::THREAT_HORNET, (uint8_t)(sum / hits * 100), (uint8_t)hits, (uint8_t)HISTORY};
```

**Karta SD.** Co sekundę program dopisuje do pliku `/szerszen.csv` wiersz `czas_ms, p_inne, p_pszczola, p_szerszen, poziom_db, trafienia, alarm` ([`sdLog()`, `:79`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L79-L86)). Czas liczony jest od włączenia, bo węzeł nie ma zegara czasu rzeczywistego. Przy alarmie zapisuje dodatkowo nagranie `/nagrania/alarm_NNNN.wav` z bufora kołowego w PSRAM: 8 s sprzed wykrycia i 4 s po nim, 16 kHz, mono, ok. 375 kB ([`recTrigger()`, `:102`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L102-L109), [`recPoll()`, `:122`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L122-L144)). Nagrania mają mniejsze wzmocnienie niż sygnał dla modelu (`REC_SHIFT`), żeby głośne dźwięki się nie przesterowały. Brak karty nie zatrzymuje pracy węzła.

**Komendy serwisowe** przez port szeregowy ([`:266`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L266-L281)): `alarm`, `status`, `reset`, `sd`, `nagraj`, `lista`, `pobierz <plik>`, `zrzut`. Z komend `lista` i `pobierz` korzysta skrypt `pobierz_sd.py`.

### 5.2. Model wykrywania szerszenia

Zamiast dużej sieci konwolucyjnej, która analizuje cały spektrogram, użyliśmy małej sieci MLP. Na jej wejście trafiają cechy akustyczne liczone wprost z widma. Cały detektor (FFT, cechy, sieć) jest w pliku [`hornet_detector.h`](vespaguard_ul_szerszen/hornet_detector.h) i nie korzysta z żadnych bibliotek ML. Obliczenia dla jednego okna zajmują na ESP32-S3 ok. 13 ms.

**Cechy.** Detektor dzieli sygnał na ramki po 2048 próbek (128 ms), przesuwane co pół ramki. Dla każdej ramki liczy FFT z oknem Hanna ([`frame()`, `hornet_detector.h:106`](vespaguard_ul_szerszen/hornet_detector.h#L106-L117), [`fft()`, `:35`](vespaguard_ul_szerszen/hornet_detector.h#L35-L53)) i uśrednia widmo z 16 ramek, czyli z ok. 1 s. Z tego widma wyznacza 40 cech ([`features()`, `:119`](vespaguard_ul_szerszen/hornet_detector.h#L119-L144)):

- profil harmoniczności (24 cechy): dla 24 kandydatów na częstotliwość podstawową od 85 do 320 Hz sprawdza, na ile prążki harmoniczne od drugiej w górę wystają ponad tło ([`comb()`, `:65`](vespaguard_ul_szerszen/hornet_detector.h#L65-L74)). Dzięki pominięciu pierwszej harmonicznej działa także wtedy, gdy mikrofon albo obudowa stłumi najniższy ton;
- maksimum profilu liczonego od pierwszej i od drugiej harmonicznej, czyli jak wyraźny jest dźwięk harmoniczny;
- rozkład energii w 12 pasmach od 62,5 Hz do 2 kHz;
- udział tego pasma w całej energii sygnału oraz zmienność głośności między ramkami, która odróżnia ciągłe brzęczenie od mowy, muzyki i stuków.

Pierwsza wersja miała 64 cechy. Ablacja (trening z kolejno usuwanymi grupami cech) pokazała, że drugi profil harmoniczności, liczony od pierwszej harmonicznej, jest nadmiarowy, więc go usunęliśmy: 24% parametrów mniej przy podobnych wynikach.

Druga harmoniczna szerszenia (ok. 230 Hz) wypada tam, gdzie podstawa pszczoły. Rozstrzygają nieparzyste harmoniczne szerszenia (ok. 115, 345, 575 Hz), których pszczoła nie wytwarza.

**Sieć.** Dwie warstwy ukryte (64 i 32 neurony, ReLU) i wyjście softmax z trzema klasami: *inne*, *pszczoła*, *szerszeń* ([`mlp()`, `:82`](vespaguard_ul_szerszen/hornet_detector.h#L82-L91)). Sieć ma 4803 parametry (ok. 19 kB). Wagi oraz średnie i odchylenia cech do standaryzacji są w [`hornet_model.h`](vespaguard_ul_szerszen/hornet_model.h), który generuje skrypt `ml/hornet/export.py`.

**Dane i trening.** Prawdziwych nagrań szerszeni jest mało, a projekt trwał jesienią, poza ich sezonem, więc nie mogliśmy nagrać własnych. Zbiór treningowy (22,6 tys. okien 1-sekundowych) łączy generator scen akustycznych, prawdziwe nagranie szerszenia azjatyckiego (projekt DAFA) oraz 12 prawdziwych nagrań mowy i nucenia jako trudne negatywy, bo głos był najczęstszym źródłem fałszywych alarmów. Ok. 20% okien pochodzi z prawdziwych nagrań. Do testu służą osobne nagrania: drugie nagranie DAFA i 47 nagrań z sieci. Generator [`ml/hornet/gen.py`](ml/hornet/gen.py) tworzy sceny trzech klas: szerszenia (95–150 Hz, zawis, przelot, często z pszczołami w tle), pszczół (180–290 Hz, od pojedynczych owadów po gwar przy wylocie) i kilkunastu innych dźwięków, m.in. mowy, muzyki, suszarki, silnika, wiatru i brumu sieci. Każda scena przechodzi przez losową augmentację: szerszeń na tle pszczół, hałas tła (ulica, wiatr, mowa, muzyka, maszyny), różne poziomy głośności i stosunek sygnału do szumu, różne pasmo przenoszenia i rezonanse (jak przy różnych mikrofonach i obudowach), pogłos oraz szum i kwantyzacja do 16 bitów jak na ESP32. Cechy w Pythonie liczy [`ml/hornet/feat.py`](ml/hornet/feat.py) tym samym algorytmem co płytka, a trening (scikit-learn, Adam) robi [`fit.py`](ml/hornet/fit.py). Pełny opis jest w [`docs/model_ml.md`](docs/model_ml.md).

### 5.3. Komunikacja LoRa

Oba węzły łączą się bezpośrednio (LoRa punkt–punkt, biblioteka RadioLib), bez LoRaWAN i bez osobnej bramki. Parametry radia są zdefiniowane w jednym miejscu:

```cpp
// lora_radio.h:12-19
constexpr float FREQ_MHZ = 868.1;   // podpasmo 868,0–868,6 MHz: limit 1%, moc do 14 dBm
constexpr float BW_KHZ = 125.0;
constexpr uint8_t SF = 7;
constexpr uint8_t CR = 5;           // 4/5
constexpr uint8_t SYNC_WORD = 0x12; // prywatna sieć
constexpr int8_t POWER_DBM = 14;
constexpr uint16_t PREAMBLE = 8;
constexpr float TCXO_V = 1.8;
```

W tym podpaśmie można nadawać z mocą 14 dBm przez najwyżej 1% czasu, czyli 36 s na godzinę. Ramka alarmowa przy SF7 nadaje się ok. 40 ms, a program i tak pilnuje limitu ([`dutyAllows()`, `vespaguard_ul_szerszen.ino:206`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L206-L209)). Na czas nadawania [`lora::send()`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/lora_radio.h#L43-L54) odpina przerwanie odbioru, żeby koniec nadawania nie udawał odebranej ramki.

Format ramki jest zdefiniowany w [`protocol.h`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/protocol.h#L13-L65):

| Pole | Bajty | Opis |
|---|---|---|
| MAGIC | 1 | stała 0xB5, odrzuca obce pakiety |
| typ | 1 | 1 – ALARM, 2 – STATUS, 3 – HEARTBEAT, 4 – ACK |
| nr węzła | 1 | `NODE_ID` nadawcy |
| nr kolejny | 1 | `seq`, pozwala wykryć powtórzone ramki |
| długość | 1 | liczba bajtów danych |
| dane | 0–16 | ALARM: rodzaj zagrożenia, pewność [%], liczba trafień i okien; STATUS: napięcie akumulatora, tryb pracy, stan rodziny, temperatura |
| CRC16 | 2 | suma kontrolna CRC16-CCITT ([`crc16()`, `:67`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/protocol.h#L67-L74)) |

Każda ramka ALARM i STATUS musi zostać potwierdzona. Węzeł przy ulu czeka na ACK do 4 s, a jeśli go nie dostanie, ponawia wysyłkę, maksymalnie trzy razy, z losową przerwą 100–600 ms ([`tryOnce()`, `:212`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L212-L231), [`sendReliable()`, `:238`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L238-L246)). Dzięki numerowi kolejnemu węzeł domowy odrzuca duplikat, gdy zgubi się samo potwierdzenie.

### 5.4. Węzeł domowy

Węzeł domowy odbiera ramki LoRa, odsyła potwierdzenia i przekazuje informacje dalej przez Wi-Fi. ACK jest wysyłany od razu po odebraniu ramki, przed jakąkolwiek komunikacją z internetem, bo ul czeka na niego tylko kilka sekund ([`onFrame()`, `vespaguard_dom_demo.ino:327`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L327-L375)). Wysyłka przez HTTPS trwa 1–2 s, dlatego Telegram i backend są obsługiwane w osobnych zadaniach FreeRTOS na drugim rdzeniu, z kolejkami wiadomości.

- **Telegram** ([`telegramTask()`, `:145`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L145-L182)): nieudane wysyłki są ponawiane z rosnącą przerwą, a po zerwaniu Wi-Fi węzeł łączy się ponownie. Co kilka sekund odpytuje Bot API o komendy `/status` i `/help` ([`pollTelegram()`, `:120`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L120-L142)). Wysyła też ostrzeżenie, gdy poziom akumulatora spadnie poniżej 20% albo przez 90 minut nie przyjdzie żadna ramka z ula ([`checkWatchdog()`, `:377`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L377-L382)).
- **Backend** ([`:184-315`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L184-L315)): węzeł domowy jest bramką dla wszystkich uli. Rejestruje każdy ul (`POST /api/hives`, odpowiedź 409 też oznacza sukces), co 5 minut wysyła heartbeat z poziomem akumulatora i siłą sygnału dla uli słyszanych w ostatnich 90 minutach, a po alarmie zgłasza zdarzenie `alert:true`, ponawiane do skutku. Po 10 minutach ciszy wysyła `alert:false`. Przy odpowiedzi 404 rejestruje ul ponownie i powtarza żądanie ([`bSend()`, `:244`](https://github.com/bilusss/vespaguard/blob/b9d2888/vespaguard_dom_demo/vespaguard_dom_demo.ino#L244-L275)).

Przykładowe powiadomienie:

```
ALARM #3: szerszeń przy ulu VG-0001!
Pewność: 86%, wykrycia: 4 z 5 okien.
Sygnał LoRa: -71 dBm
```

### 5.5. Backend i aplikacja

Backend ([`app/worker/src/index.js`](https://github.com/bilusss/vespaguard/blob/b9d2888/app/worker/src/index.js)) działa na Cloudflare Workers z bazą D1 (schemat w [`app/worker/migrations/`](app/worker/migrations/)). Czas zdarzeń nadaje serwer, więc węzły nie potrzebują zegara. Endpointy dla węzłów (rejestracja, heartbeat, zdarzenia) są otwarte, a odczyt i edycja uli wymagają zalogowania. Hasła są przechowywane jako skróty PBKDF2. Ul jest uznawany za niedostępny po 10 minutach bez danych, a alarm wygasa sam 5 minut po ostatnim zdarzeniu `alert:true` ([`hiveJson()`, `:159`](https://github.com/bilusss/vespaguard/blob/b9d2888/app/worker/src/index.js#L159-L180)); oba czasy ustawia się w `wrangler.jsonc`.

Aplikacja ([`app/mobile/App.js`](https://github.com/bilusss/vespaguard/blob/b9d2888/app/mobile/App.js)) jest napisana w Expo (React Native) i działa na telefonie oraz w przeglądarce. Pokazuje listę uli ze stanem, poziomem akumulatora i sygnałem oraz dziennik wykryć, a dane odświeża co 5 s. Przy aktywnym alarmie użytkownik może przesunięciem przycisku zgłosić, że się nim zajmuje ([`Claim`, `:102`](https://github.com/bilusss/vespaguard/blob/b9d2888/app/mobile/App.js#L102-L146)), co widzą pozostali opiekunowie pasieki.

---

## 6. Testy i wyniki

Układ składaliśmy etapami i sprawdzaliśmy każdy element osobno: najpierw same płytki i łączność LoRa, potem mikrofon (poziom dźwięku w Serial Plotter i ton z generatora), kartę SD, a na końcu tor zasilania, najpierw bez XIAO, a potem z nim.

| Test | Wynik |
|---|---|
| LoRa ul → dom, ok. 20 cm | ACK w pierwszej próbie po 77–80 ms, RSSI −7…−29 dBm, SNR ok. 12–13 dB |
| Ręczny alarm → Telegram | wiadomość po ok. 1,2–1,7 s |
| Syntetyczna pszczoła / szerszeń / szum z głośnika | pszczoła p = 0,99–1,00 bez alarmu; szerszeń p = 1,00, alarm po ok. 3 s; szum „inne” 1,00 bez alarmu |
| Nagranie szerszenia odtwarzane przy mikrofonie | p = 0,60–1,00, alarmy dotarły na Telegram; nagranie pszczół rozpoznane jako pszczoła, bez alarmu |
| Alarm → backend | ul `VG-0001` zarejestrowany, heartbeat i zdarzenie `alert:true` zapisane (HTTP 201) |
| Karta SD | CSV zapisywany co sekundę; nagranie 12 s zapisane w 1,6 s i odczytane na PC |
| Obliczenia modelu | ok. 13 ms na okno 1 s |
| Wodoszczelność obudów | 10 min pod prysznicem, ręcznik w środku bez zmiany masy |

Wyniki modelu poza płytką (szczegóły w [`docs/model_ml.md`](docs/model_ml.md#wyniki-i-testy)):

- na 47 prawdziwych nagraniach testowych z sieci (12 z szerszeniem, 35 bez: pszczoły, osy, trzmiele, mucha, mowa, nucenie, muzyka) recall wynosi 0,67, precision 0,50, swoistość 0,77, a F1 0,57;
- na prawdziwym nagraniu szerszenia DAFA nr 2, którego model nie widział przy treningu, alarm był aktywny przez cały czas obecności szerszenia;
- na syntetycznym zbiorze testowym (3600 okien) trafność wynosi 88%, F1 dla klasy „szerszeń” 0,88, a AUC 0,97;
- fałszywe alarmy zdarzały się najczęściej przy muzyce, trzmielach i głosie, które również mają wyraźny szereg harmoniczny w zakresie szerszenia. Pszczoły, osy i mucha nie wywołały alarmu;
- sprawdziliśmy odporność na warunki: zmiana głośności o 40 dB prawie nie wpływa na wykrywanie (8, 8 i 7 z 12 nagrań); sam hałas uliczny, wiatr i mowa nie wywołały alarmu; szerszeń 10 dB głośniejszy od tła był wykrywany w 5–7 z 12 nagrań;
- najsłabsze punkty to szerszeń zagłuszony przez pszczoły (przy równej głośności alarm w 4 z 12 nagrań) i muzyka, która sama potrafi wywołać alarm.

Decyzja zapada po 3–5 s słyszalnego brzęczenia, a powiadomienie przychodzi ok. 1,5 s później, więc wymaganie powiadomienia w ciągu 2 minut jest spełnione z dużym zapasem. Sezon szerszeni skończył się przed ukończeniem prototypu, dlatego test z żywymi szerszeniami w pasiece planujemy w sezonie 2027. Zasięgu w terenie jeszcze nie mierzyliśmy; jeśli ul stoi daleko od domu, można zwiększyć SF do 9–10 na obu węzłach, kosztem dłuższego nadawania.

---

## 7. Bilans energetyczny

Bilans policzyliśmy na podstawie danych katalogowych, w trzech wariantach (pełne obliczenia: [`docs/bilans_energii.md`](docs/bilans_energii.md)). Węzeł działa cały czas, bez usypiania. Najwięcej energii zużywa ESP32-S3 z pracującym procesorem (ok. 27–50 mA), dalej radio SX1262 w trybie nasłuchu (ok. 4,6 mA) i karta SD. Nadawanie LoRa pobiera ok. 90 mA, ale trwa ok. 40 ms na ramkę, więc w skali doby jest pomijalne.

| Wariant | Prąd na 3,3 V | Energia z akumulatora na dobę | Praca bez słońca |
|---|---|---|---|
| optymistyczny | 32 mA | 3,1 Wh | ok. 9 dób |
| nominalny | 41 mA | 3,9 Wh | ok. 7 dób |
| pesymistyczny | 75 mA | 7,1 Wh | ok. 4 doby |

Energię z akumulatora liczyliśmy dla zasilania XIAO napięciem 3,3 V z modułu Waveshare (sprawność ok. 86%, pobór własny modułu do 2 mA), a czas pracy bez słońca dla trzech ogniw 18650, z których wykorzystujemy ok. 80% pojemności (ok. 29 Wh). Panel 10 W daje według średnich miesięcznych dla Krakowa od ok. 9,8 Wh na dobę w grudniu do ok. 36 Wh w lipcu, po uwzględnieniu sprawności ładowania i strat. Pokrywa więc zużycie przez cały rok, nawet w wariancie pesymistycznym, a w sezonie szerszeni, od lipca do października, daje kilkukrotnie więcej energii, niż węzeł potrzebuje.

---

## 8. Rozwiązania rozważane i ślepe zaułki

### 8.1. Temat i koncepcja

| Rozważane | Dlaczego odpadło |
|---|---|
| Inne tematy z burzy mózgów: jakość wody w stawach hodowlanych, odstraszanie ptaków, poziom wody w studni | Wybraliśmy ochronę uli; pomysł skonsultowaliśmy z pszczelarzem. |
| Pułapka na szerszenie | Skupiliśmy się na samym wczesnym ostrzeganiu pszczelarza. |
| Ocena stanu rodziny (brak matki, rójka) | Publiczne zbiory nagrań z uli powstały z mikrofonem wewnątrz ula, a modele uczone na jednym ulu słabo działają na innych. Własnych etykiet nie zdobędziemy, więc odłożyliśmy ten pomysł; miejsce na tę informację zostało w ramce STATUS. |

### 8.2. Zasilanie

| Rozważane | Dlaczego odpadło |
|---|---|
| Ładowarka Adafruit bq25185 z jednym ogniwem | Tańsza, ale wymagała lutowania, nie miała stabilizowanego wyjścia 3,3 V i jest przeznaczona do paneli 5–7 V. Waveshare 16120 ma wszystko na płytce, obsługuje panel 18 V i większy akumulator. |
| Starsza wersja Waveshare Solar Power Manager (D) | Duży pobór prądu w spoczynku. |
| Zasilanie XIAO przez USB 5 V | Zastąpione bezpośrednim zasilaniem 3,3 V z modułu, bez kabla USB między obudowami. |
| Zasilanie modułu karty SD z 5 V | Moduł jest przeznaczony do 3,3 V i nie ma stabilizatora. |

### 8.3. Komunikacja i powiadomienia

| Rozważane | Dlaczego odpadło |
|---|---|
| Wi-Fi w węźle przy ulu | W pasiece nie ma sieci, a moduł Wi-Fi pobiera kilka razy więcej prądu niż reszta układu. Węzeł ma tylko LoRa, a dom jest bramką. |
| Przesyłanie dźwięku przez LoRa i analiza na serwerze | Limit 1% to ok. 36 s nadawania na godzinę, czyli kilka sekund skompresowanego dźwięku. Przez radio idą tylko zdarzenia i status. |
| SMS przez modem GSM lub bramkę SMS | Modem w pasiece to większy pobór energii i karta SIM; Telegram jest darmowy i ma gotowe API botów. |
| Platforma ThingsBoard | Zbyt rozbudowana jak na ten projekt; wystarczają Telegram i lekki backend. |
| Backend na darmowym planie Render | Serwer usypiał się i budził nawet minutę. Węzeł domowy dostał na to osobne zadanie z długim limitem czasu, a backend przenieśliśmy na Cloudflare Workers + D1. |
| Brak limitu alarmów (każde wykrycie = wiadomość) | Przy ciągłym brzęczeniu zalewało Telegram i zużywało limit czasu nadawania. Został odstęp między alarmami. |
| Biblioteka RadioLib 8.0 | Zmienione API, kod się nie kompiluje; zostaliśmy przy 7.8.1. |

### 8.4. Wykrywanie i model

| Rozważane | Dlaczego odpadło |
|---|---|
| Duży model (np. językowy) na płytce | Nie mieści się w pamięci i nie jest potrzebny; do klasyfikacji dźwięku wystarcza MLP z kilkoma tysiącami wag. |
| Alarm po przekroczeniu progu głośności | Działał ([`vespaguard_ul_demo/`](vespaguard_ul_demo/)), ale reagował na każde klaśnięcie i stuknięcie. Został jako wersja zapasowa. |
| Model „klaśnięcie” (MLP 12-16-8-1, [`vespaguard_ul_tinyml/`](vespaguard_ul_tinyml/)) | Posłużył do sprawdzenia całego toru TinyML – LoRa – Telegram. Uczony tylko na danych syntetycznych, na prawdziwym mikrofonie nie rozpoznawał niczego. Wniosek przenieśliśmy do modelu szerszenia: prawdziwe nagrania w treningu, augmentacja toru audio, test na nagraniach spoza treningu. |
| Pierwsza wersja detektora szerszenia tylko na danych syntetycznych | Nie wykryła prawdziwego szerszenia ani razu (był cichy i zagłuszony hałasem ulicy). Pomogło dodanie hałasu ulicznego i słabszego sygnału do danych, normalizacja cech i prawdziwe nagranie w treningu. |
| Sceny z szerszeniem całkiem zagłuszonym przez tło | Model uczył się alarmować na sam szum. Ustawiliśmy minimalny poziom szerszenia względem tła. |
| Mniejsza sieć 32-16 | Rzadziej myliła się na innych dźwiękach, ale wyraźnie gorzej wykrywała szerszenia przy stłumionym dole pasma. Została 64-32. |
| Douczanie na nagraniach z sieci (Hall i in. 2025, buzzOmeter, iNaturalist, YouTube) | Ok. 2 GB nagrań, żaden wariant nie poprawił wyników na zbiorze testowym. |
| Sieć konwolucyjna na spektrogramie (TensorFlow Lite, Edge Impulse) | Wymaga dużo danych, których nie mieliśmy, i znacznie większego modelu. |
| Własne nagrania szerszeni | Projekt trwał poza sezonem szerszeni. Nagrania WAV zapisywane przez węzeł przy alarmach posłużą do douczenia. |
| Ciągłe nagrywanie dźwięku na kartę | 32 kB/s, czyli ok. 2,7 GB na dobę, i ciągłe obciążenie magistrali SPI wspólnej z radiem. Zamiast tego CSV z wynikami i nagrania tylko przy wykryciu. |

### 8.5. Narzędzia

| Rozważane | Dlaczego odpadło |
|---|---|
| Rozpoznawanie płytek po numerze portu USB | Numery portów zmieniają się po każdym podłączeniu; `monitor.py` i `pobierz_sd.py` rozpoznają płytki po adresie MAC. |

---

## 9. Wkład członków zespołu

Każda osoba odpowiadała za jedną główną część systemu, a przy uruchamianiu prototypu pracowali wszyscy.

| Osoba | Główna część | Wkład |
|---|---|---|
| Bartosz Łyczak | Kierownik projektu | Organizacja i nadzór nad pracą zespołu, propozycja tematu. Kontakt z pszczelarzem i spotkanie w pasiece. Przegląd gotowych modeli ML do analizy dźwięku z ula. Lutowanie i złożenie prototypu. Projekt interfejsu aplikacji i opis jej funkcji. |
| Mateusz Wątor | Zakupy, uruchomienie sprzętu, dokumentacja | Karta projektu i notatki z burzy mózgów. Lista komponentów, sprawdzenie dostępności i zakupy. Diagram przepływu informacji. Pierwsze podłączenie podzespołów i pomiary, sprawdzenie paneli, kontakt z pszczelarzem, debugowanie sprzętu. Wdrożenie zmian w węzłach. Dokumentacja techniczna. |
| Jakub Żak | Audio i model ML | Bilans energetyczny ([`docs/bilans_energii.md`](docs/bilans_energii.md)). Przegląd zbiorów danych i plan TinyML. Testy komunikacji LoRa i Telegrama. Model testowy „klaśnięcie”, a potem model szerszenia: dane, cechy, trening, eksport do C, testy na sprzęcie ([`ml/`](ml/), [`pc_test/`](pc_test/), [`tools/`](tools/), [`docs/model_ml.md`](docs/model_ml.md)). |
| Łukasz Bilski | Schemat, druk, integracja firmware | Schemat połączeń w KiCad. Przegląd zbiorów danych. Druk obudów (prototyp i wersja końcowa). Debugowanie sprzętu. Test toru na modelu „klaśnięcie”. Wdrożenie modelu szerszenia w węźle przy ulu, zapis CSV i nagrań WAV, rozszerzenie komunikacji między płytkami i bramka do backendu. Repozytorium oraz narzędzia `monitor.py` i `pobierz_sd.py`. |
| Bartłomiej Bieda | Zasilanie i obudowy | Układ ładowania akumulatora i zasilania (panel, Waveshare Solar Power Manager, ogniwa 18650). Projekt obudów 3D z myślą o wodoszczelności i przepuszczaniu dźwięku ([`obudowa/`](obudowa/)). Zabezpieczenie przed wilgocią: lakierowanie, uszczelnienie połączeń i pokrywy. Instrukcja montażu i test wodoszczelności. |
| Antoni Pokrzywa | Komunikacja i aplikacja | Optymalizacja zużycia energii i wybór miejsca montażu przy ulu. Pierwsza wersja komunikacji LoRa między płytkami i powiadomień w Telegramie, połączenie LoRa z modelem, identyfikatory urządzeń. Backend (Cloudflare Workers + D1) i aplikacja do monitorowania uli ([`app/`](app/)), z usuwaniem alertów i logowaniem. |
