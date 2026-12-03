# Model ML – detektor szerszenia

Autor części audio/ML: Jakub Żak, zespół 1 (audio/ML) razem z Łukaszem Bilskim.

## W skrócie

Węzeł przy ulu co ok. 1 s klasyfikuje dźwięk jako „inne”, „pszczoła” albo „szerszeń” i wysyła alarm LoRa tylko przy szerszeniu.

- **Zasada:** szerszeń macha skrzydłami ok. 100–150 razy/s, a pszczoła ok. 200–260 razy/s. Model rozpoznaje to po odstępie harmonicznych w widmie, więc działa także wtedy, gdy mikrofon albo obudowa stłumi najniższy ton.
- **Model:** MLP 40-64-32-3 (4803 parametry, ok. 19 kB). 40 cech wejściowych to wynik ablacji: pierwotne 64 cechy zawierały nadmiarowy drugi profil harmoniczności. Inferencja działa w czystym C na ESP32-S3, bez TensorFlow Lite i innych bibliotek ML.
- **Czas obliczeń na płytce:** ok. 13 ms na 1-sekundowe okno (pomiar zespołu).
- **Alarm:** p(szerszeń) ≥ 0,70 w co najmniej 3 z 5 ostatnich okien i w bieżącym oknie, najwyżej raz na 10 s (wartość testowa).
- **Dane:** 22,6 tys. okien 1-sekundowych z generatora scen akustycznych i z prawdziwych nagrań (szerszeń, mowa, nucenie), wszystko z augmentacją toru audio. Ewaluacja na osobnych, prawdziwych nagraniach, których model nie widział.
- **Wynik na 47 prawdziwych nagraniach testowych:** recall 0,67, precision 0,50, F1 0,57; na syntetycznym zbiorze testowym F1 klasy „szerszeń” 0,88, AUC 0,97.

| Plik | Co zawiera |
| --- | --- |
| [`vespaguard_ul_szerszen/hornet_detector.h`](../vespaguard_ul_szerszen/hornet_detector.h) | FFT, cechy, MLP, strumieniowe przetwarzanie ramek |
| [`vespaguard_ul_szerszen/hornet_model.h`](../vespaguard_ul_szerszen/hornet_model.h) | wagi i normalizacja cech (generowane przez `ml/hornet/export.py`) |
| [`vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino`](../vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L167) | `pollDetector()`: odczyt I2S, decyzja 3 z 5, alarm, zapis CSV i WAV na SD |
| [`ml/hornet/`](../ml/hornet/) | skrypty treningowe i instrukcja |
| [`pc_test/`](../pc_test/) | ten sam model na PC (mikrofon albo plik audio) |
| [`tools/parity.cpp`](../tools/parity.cpp) | test zgodności C vs Python |

## Dane

Publicznych, czystych nagrań szerszeni w locie jest bardzo mało, dlatego zbiór treningowy łączy trzy źródła:

1. **Generator scen akustycznych** ([`ml/hornet/gen.py`](../ml/hornet/gen.py)): parametryczny model dźwięku owadów i tła. Zakresy częstotliwości odpowiadają pomiarom na prawdziwych nagraniach (szerszeń azjatycki z DAFA ok. 118 Hz, szerszeń europejski ze zbioru buzzOmeter ok. 121 Hz).
2. **Prawdziwe nagrania** szerszenia oraz mowy i nucenia jako trudne negatywy.
3. **Augmentacja toru audio**: każda scena i każde prawdziwe nagranie przechodzi przez losowy tor (pasmo przenoszenia, obudowa, pogłos, szum, mikrofon ESP32). Prawdziwe nagrania występują w 12 wariantach.

**Skład zbioru treningowego** (22 642 okna po ok. 1 s):

| Klasa | Okna | Źródło |
| --- | --- | --- |
| szerszeń | 6 192 | 6 000 z generatora + 192 z prawdziwego nagrania szerszenia azjatyckiego (DAFA nr 1, 12 wariantów augmentacji) |
| pszczoła | 6 000 | generator: od pojedynczych pszczół po gwar przy wylotku |
| inne | 10 450 | 6 000 z generatora (16 rodzajów dźwięków) + 4 450 z 12 prawdziwych nagrań mowy, nucenia i śpiewu (12 wariantów augmentacji) |

Ok. 20% okien pochodzi z prawdziwych nagrań. Testy (opisane w „Wyniki i testy”) używają wyłącznie danych spoza treningu.

**Prawdziwe nagrania.** Projekt DAFA, repozytorium [Barrois/Detecteur-ESP32-Cam-Blob-Detector](https://github.com/Barrois/Detecteur-ESP32-Cam-Blob-Detector). To dwa pliki po ok. 35 s: szerszeń azjatycki (*Vespa velutina*) na tle hałasu ulicznego. Częstotliwość machania skrzydłami w tych nagraniach to ok. 118 Hz.

| Plik | Fragment z szerszeniem | Użycie |
| --- | --- | --- |
| `Son-2019-08-16-09-39_bruit_rue+frelon_1.wav` | 6,5–25 s | trening, 12 kopii z losową augmentacją toru audio (ok. 190 okien) |
| `Son-2019-08-16-09-39_bruit_rue+frelon_2.wav` | 11,5–35,5 s | tylko test |

Fragmenty z szerszeniem zostały zaznaczone ręcznie na spektrogramie.

**Trudne negatywy.** Głos ma szereg harmoniczny w zakresie szerszenia i był głównym źródłem fałszywych alarmów. Po dodaniu 12 nagrań mowy, nucenia i śpiewu (YouTube) do klasy „inne” fałszywe alarmy na nagraniach testowych spadły z 15 do 8 na 35.

**Generator scen** ([`ml/hornet/gen.py`](../ml/hornet/gen.py)): 3000 scen po ok. 2 s na klasę, czyli 6000 okien na klasę. Zestaw testowy to osobne 600 scen na klasę.

| Klasa | Co jest w scenie |
| --- | --- |
| szerszeń | 1 szerszeń (w 30% scen dwa), f0 95–150 Hz, harmoniczne z losowymi amplitudami, dryf f0, nieregularne uderzenia skrzydeł, zawis / przelot / krążenie; w 50% scen pszczoły w tle, 3–25 dB ciszej |
| pszczoła | 1–3 pszczoły (40%) albo 5–25 pszczół jak przy wylocie (60%), f0 ok. 180–290 Hz, często szum ula |
| inne | jeden z 16 dźwięków (mowa, muzyka, suszarka, wentylator, odkurzacz, mucha, komar, silnik, ulica, wiatr, ptaki, świerszcze, brum sieci 50/100 Hz, ton, szum), w 30% scen dwa naraz |

**Augmentacja.** Każda scena z generatora i każdy wariant prawdziwego nagrania dostaje losowe warunki akustyczne, żeby model nie przeuczył się na jednym mikrofonie, jednej obudowie i jednym otoczeniu:

| Co zmieniamy | Jak | Po co |
| --- | --- | --- |
| szerszeń na tle pszczół | w 50% scen z szerszeniem pszczoły w tle, 3–25 dB ciszej | sytuacja przy ulu |
| kilka źródeł naraz | w 30% scen dwa szerszenie; w 30% scen „inne” dwa dźwięki jednocześnie | realistyczne, złożone sceny |
| hałas tła | w 80% scen ulica, wiatr, mowa, muzyka, maszyny itp., od 6 dB głośniejsze do 30 dB cichszego niż owad | odporność na hałas |
| szum otoczenia | zawsze, stosunek sygnału do szumu 5–40 dB | cichy owad daleko od mikrofonu |
| poziom głośności | losowy, ok. 45 dB rozpiętości (od cichego do głośnego) | owad blisko i daleko |
| pasmo przenoszenia toru | w 85% scen: wąskie (filtr górnoprzepustowy 250–600 Hz), średnie (180–400 Hz) albo szerokie (70–220 Hz), do tego rezonanse obudowy i przesterowanie | różne mikrofony i obudowy |
| pogłos | w 70% scen, czas zaniku losowy | odbicia od ula i otoczenia |
| mikrofon ESP32 | szum własny i kwantyzacja do 16 bitów | zgodność z płytką |

Etykieta: jeśli w scenie jest szerszeń, cała scena jest „szerszeniem”, także gdy w tle są pszczoły. Dzięki temu model uczy się wykrywać szerszenie przy ulu.

## Przetwarzanie i cechy

Od dźwięku do alarmu jest sześć kroków. Kroki 2–4 liczy się identycznie w Pythonie ([`ml/hornet/feat.py`](../ml/hornet/feat.py)) i w C ([`hornet_detector.h`](../vespaguard_ul_szerszen/hornet_detector.h)), co sprawdza test zgodności.

1. **Odczyt mikrofonu.** ICS-43434 przez I2S: 16 kHz, 24 bity, bloki po 512 próbek (32 ms), przesunięcie o 8 bitów do int16 ([`pollDetector()`](../vespaguard_ul_szerszen/vespaguard_ul_szerszen.ino#L167)).
2. **Ramka i FFT.** 2048 próbek co 1024 (64 ms): usunięcie składowej stałej, okno Hanna, FFT radix-2 z tablicą współczynników. Rozdzielczość 7,8 Hz ([`Detector::frame()`](../vespaguard_ul_szerszen/hornet_detector.h#L106), [`fft()`](../vespaguard_ul_szerszen/hornet_detector.h#L35)).
3. **Okno decyzji.** Średnie widmo mocy z 16 ramek (ok. 1 s), zakres 0–2000 Hz w skali dB ([`Detector::push()`](../vespaguard_ul_szerszen/hornet_detector.h#L147)).
4. **40 cech.** Opisane w tabeli niżej ([`Detector::features()`](../vespaguard_ul_szerszen/hornet_detector.h#L119), [`comb()`](../vespaguard_ul_szerszen/hornet_detector.h#L65)).
5. **MLP.** Standaryzacja cech, 40 → 64 → 32 → 3, softmax ([`mlp()`](../vespaguard_ul_szerszen/hornet_detector.h#L82)).
6. **Decyzja.** Okno liczy się jako szerszeń przy p ≥ 0,70. Alarm idzie przy 3 z 5 ostatnich okien i szerszeniu w bieżącym oknie: ramka `ALARM{THREAT_HORNET, średnie p×100, trafienia, 5}` przez LoRa oraz nagranie WAV na kartę SD.

| Ile | Cecha | Co mówi |
| --- | --- | --- |
| 24 | profil harmoniczności: dla 24 kandydatów f0 od 85 do 320 Hz (skala logarytmiczna, co ok. 6%), o ile dB prążki k·f0 dla k ≥ 2 (do 1400 Hz) wystają ponad doliny między nimi, minus mediana profilu | gdzie leży szereg harmoniczny: szczyt przy ok. 120 Hz to szerszeń, przy ok. 230 Hz pszczoła; liczony od 2. harmonicznej, więc odporny na stłumienie podstawy |
| 2 | maksimum profilu liczonego od 1. i od 2. harmonicznej | jak wyraźny jest dźwięk harmoniczny |
| 12 | kształt widma: energia w 12 pasmach 62,5–2000 Hz minus ich średnia | gdzie leży energia (np. szum suszarki, gwizd) |
| 1 | udział pasma 60–2000 Hz w całym widmie | czy dźwięk jest „owadzi”, czy wysoki |
| 1 | odchylenie standardowe głośności 16 ramek | mowa i muzyka skaczą, buczenie jest równe |

Kluczowy szczegół: 2. harmoniczna szerszenia (ok. 230 Hz) leży tam, gdzie podstawa pszczoły. Rozstrzygają nieparzyste harmoniczne szerszenia (ok. 115, 345, 575 Hz), których pszczoła nie wytwarza.

Pamięć: bufory detektora zajmują ok. 50 kB RAM (globalnie, nie na stosie), a wagi ok. 19 kB we flash.

## Architektura i trening

Sieć to MLP 40-64-32-3 trenowany w scikit-learn. Wagi są eksportowane do pliku C, a płytka wykonuje tylko inferencję.

| Parametr | Wartość |
| --- | --- |
| Wejście | 40 cech, standaryzowane (średnia i odchylenie z danych treningowych, zapisane w `hornet_model.h`) |
| Warstwy ukryte | 64 i 32 neurony, ReLU |
| Wyjście | 3 neurony, softmax: inne / pszczoła / szerszeń |
| Parametry | 4803 (40·64+64 + 64·32+32 + 32·3+3), float32, ok. 19 kB |
| Trening | `MLPClassifier(hidden_layer_sizes=(64, 32), activation='relu', alpha=1e-3, max_iter=400, early_stopping=True, n_iter_no_change=20, random_state=0)`, optymalizator Adam, funkcja błędu log-loss |
| Środowisko | Python 3.13, numpy 2.5, scipy 1.18, scikit-learn 1.9; ffmpeg opcjonalnie (mp3) |

Architekturę dobraliśmy porównawczo. Wersja 32-16 dawała mniej fałszywych okien, ale wyraźnie gorzej wykrywała prawdziwego szerszenia przy stłumionym dole pasma, więc została 64-32. Regresja logistyczna (bez warstw ukrytych) okazała się za słaba już przy modelu klaśnięcia.

**Jak powtórzyć trening** (szczegóły w [`ml/hornet/README.md`](../ml/hornet/README.md)). Ziarna losowości są stałe, więc wynik jest powtarzalny. Nagrania mowy z `data_real/inne/` pochodzą z YouTube i ze względu na licencje nie są dołączone do repo; bez nich trening da model bardziej podatny na fałszywe alarmy od głosu.

1. Zainstaluj zależności: `pip install -r ml/requirements.txt`. Potrzebny jest też Git.
2. `python prepare_data.py`: klonuje nagrania DAFA do `data_raw/` i wycina fragment treningowy do `data_real/szerszen/`.
3. `python train.py 3000`: generuje 3000 scen na klasę i dokłada prawdziwe nagrania z `data_real/` → `data.npz`. Trwa ok. 10 min na 2 rdzeniach.
4. `python fit.py 64,32`: trening i wyniki na syntetycznym zbiorze testowym → `model.pkl`.
5. `python evalreal.py model.pkl` i `python evalneg.py model.pkl`: test na nagraniu DAFA nr 2 i pomiar fałszywych alarmów.
6. `python export.py model.pkl ../../vespaguard_ul_szerszen/hornet_model.h`: wagi do C, plik testowy oraz wagi dla narzędzia na PC.
7. Z katalogu głównego repo: `g++ -O2 -std=c++17 -D_USE_MATH_DEFINES -o parity tools/parity.cpp && ./parity ml/hornet/test_dafa2.raw`. Wynik porównaj z `ml/hornet/test_dafa2_ref.txt` (różnica ok. 0).
8. Kompilacja i wgranie szkicu `vespaguard_ul_szerszen` jak w głównym README.

Douczanie na nowych nagraniach: wrzuć pliki do `data_real/{inne,pszczola,szerszen}/` i powtórz kroki 3–7. Nagrania testowe trzymaj osobno.

## Wyniki i testy

Wszystkie wyniki dotyczą modelu w repo (40 cech). Żadne z nagrań testowych nie było użyte w treningu.

**Prawdziwe nagrania z sieci** (47 nagrań: 12 z szerszeniem, 35 bez: pszczoły 8, nucenie 8, mowa 4, muzyka 4, mucha 4, osa 4, trzmiel 3). Liczymy jak na płytce: nagranie z szerszeniem jest wykryte, jeśli choć raz zapalił się alarm (3 z 5 okien).

| Miara | Wartość | Co znaczy |
| --- | --- | --- |
| Recall (czułość) | 0,67 (8/12) | ile nagrań z szerszeniem dało alarm |
| Precision (precyzja) | 0,50 (8/16) | ile alarmów było prawdziwych |
| Specificity (swoistość) | 0,77 (27/35) | ile nagrań bez szerszenia przeszło bez alarmu |
| F1 | 0,57 | średnia harmoniczna precision i recall |

Fałszywe alarmy według rodzaju: muzyka 3/4, trzmiel 2/3, nucenie 2/8, mowa 1/4, pszczoły 0/8, osa 0/4, mucha 0/4. Mylą model głównie dźwięki o szeregu harmonicznym w zakresie szerszenia (muzyka, głos, trzmiel ok. 150 Hz).

Zbiór jest mały, więc wynik zależy od losowości treningu (5 treningów: F1 = 0,51 ± 0,04).

**Prawdziwy szerszeń, nagranie DAFA nr 2:** alarm aktywny przez 100% czasu obecności szerszenia.

**Szerszeń na tle prawdziwych pszczół** (12 nagrań szerszenia zmiksowanych z nagraniami pszczół; w ilu był alarm):

| Pszczoły względem szerszenia | Nagrania z alarmem |
| --- | --- |
| tak samo głośno | 4/12 |
| 6 dB głośniej | 1/12 |
| 12 dB głośniej | 0/12 |
| same pszczoły (kontrola) | 1/8 (fałszywy) |

**Odporność na poziom głośności i hałas** (12 nagrań szerszenia, po 60 s; w ilu był alarm). W kontroli „sam hałas” alarmu nie powinno być:

| Warunki | Szerszeń: nagrania z alarmem | Sam hałas: fałszywy alarm |
| --- | --- | --- |
| głośno / średnio / cicho (zmiana poziomu o 40 dB) | 8 / 8 / 7 z 12 | – |
| hałas uliczny, szerszeń 10 dB głośniej / tak samo głośno | 7 / 4 z 12 | 0/12 |
| wentylator, 10 dB / 0 dB | 7 / 7 z 12 | 1/12 |
| wiatr, 10 dB / 0 dB | 5 / 3 z 12 | 0/12 |
| mowa, 10 dB / 0 dB | 5 / 1 z 12 | 0/12 |
| muzyka, 10 dB / 0 dB | 7 / 5 z 12 | 6/12 |

Głośność prawie nie ma znaczenia (cechy opisują kształt widma). Hałas sam nie wywołuje alarmu, ale przy równej głośności zagłusza szerszenia. Najtrudniejsza jest muzyka.

**Syntetyczny zbiór testowy** (3600 okien): trafność 88%, dla klasy „szerszeń” precision 0,92, recall 0,85, F1 0,88, AUC 0,97.

### Ablacja cech

Pierwotny model miał 64 cechy. Trenowaliśmy go kolejno bez jednej grupy cech (średnia z 3 treningów):

| Wariant | Cech | Syntetyczne okna szerszenia wykryte | Nagrania z szerszeniem z alarmem (/12) | Fałszywe alarmy (/35) |
| --- | --- | --- | --- | --- |
| wszystkie | 64 | 83% | 7,7 | 7,0 |
| **bez profilu od 1. harmonicznej** | **40** | **80%** | **8,0** | **7,3** |
| bez profilu od 2. harmonicznej | 40 | 83% | 8,7 | 10,0 |
| bez 12 pasm widma | 52 | 79% | 7,3 | 11,3 |
| tylko kształt widma | 14 | 54% | 6,0 | 7,3 |

Profil od 1. harmonicznej okazał się nadmiarowy, więc go usunęliśmy: 40 cech i 24% parametrów mniej przy podobnych wynikach. Bez pozostałych grup przybywa fałszywych alarmów.

**Zgodność Python vs C:** na nagraniu testowym prawdopodobieństwa z C i z Pythona są zgodne do 4. miejsca po przecinku (różnica ≤ 0,0001, czyli tylko zaokrąglenie zapisu).

**Testy zespołu na płytce:**

- syntetyczne nagrania pszczoły, szerszenia i szumu odtwarzane przy mikrofonie ([`dzwieki_testowe/playtest.py`](../dzwieki_testowe/playtest.py)): wszystkie trzy rozpoznane poprawnie;
- nagranie szerszenia z YouTube: alarm doszedł do węzła domowego i na Telegram;
- obliczenia trwały ok. 13 ms na okno, ACK przychodził po ok. 80 ms, powiadomienie na Telegramie po ok. 1,5 s.

## Ograniczenia

Największe ograniczenie to mało prawdziwych danych: jedno źródło nagrań szerszenia w treningu i mały zbiór testowy (12 nagrań z szerszeniem).

- **Gatunki:** model nie rozróżnia gatunków szerszeni. Na prawdziwych danych sprawdzono tylko szerszenia azjatyckiego. Szerszeń europejski (*Vespa crabro*, ok. 121 Hz wg zbioru buzzOmeter) jest pokryty syntetycznym zakresem 95–150 Hz. Osy i trzmiele nie mają osobnej klasy; trzmiele (ok. 150 Hz) bywają mylone z szerszeniem.
- **Stłumiony dół pasma** (słaby mikrofon, obudowa) obniża wykrywalność; augmentacja toru audio łagodzi to tylko częściowo.
- **Szerszeń zagłuszony przez pszczoły** (pszczoły tak samo głośno lub głośniej) jest zwykle uznawany za pszczołę: alarm tylko w 4/12 nagrań przy równej głośności. W treningu pszczoły w tle były zawsze ciszej od szerszenia; trening na mieszankach z prawdziwymi pszczołami pomagał tylko kosztem fałszywych alarmów.
- **Fałszywe alarmy** pochodzą najczęściej od muzyki, a rzadziej od głosu i trzmieli, które też mają szereg harmoniczny w zakresie szerszenia.
- **Brak testów przy prawdziwym ulu:** wyniki pochodzą z symulacji, nagrań DAFA i odtwarzania nagrań przy mikrofonie.
- **Czas pracy:** model działa cały czas. Usypiania nie ma, a tryby zależne od baterii są tylko w protokole. Odczyt napięcia baterii w kodzie to stała 3800 mV.

## Rozważane rozwiązania, które odpadły

Główne decyzje w części audio/ML wynikały z małej ilości danych o szerszeniach i z limitów LoRa.

| Rozważane | Dlaczego odpadło albo zostało odłożone |
| --- | --- |
| Klasyfikacja stanu rodziny (brak matki, rójka) modelem z publicznych danych | Modele z jednego ula słabo przenoszą się na inne (BeeTogether: 34–84% na nowym ulu). Matki nie możemy wyjąć, więc własnych etykiet nie będzie. Plan: autoenkoder (wykrywanie anomalii) na ok. 7 dniach nagrań z ula; poza zakresem tego etapu. |
| Publiczne zbiory z ula: NU-Hive, Smart Bee Colony Monitor, UrBAN, MSPB, Mendeley (utrata matki) | Mikrofon we wnętrzu ula albo gotowe cechy zamiast dźwięku; brak szerszeni. Nie pasują do mikrofonu przy wylotku. |
| Douczanie na nagraniach z sieci (Hall i in. 2025, buzzOmeter, iNaturalist, freesound, YouTube) | Ok. 2 GB, kilka wariantów; żaden nie poprawił wyników na zbiorze testowym (krótkie nagrania różnej jakości, etykiety wyznaczane automatycznie). Zostały tylko nagrania mowy jako trudne negatywy. |
| Szerszeń mieszany z prawdziwymi pszczołami w treningu | Lepiej na tle pszczół, ale prawie 2× więcej fałszywych alarmów. Odłożone do nagrań spod ula. |
| Trzmiele i osy jako „inne” | Model gubił prawdziwe szerszenie: mają zbliżone f0 (111–150 Hz). |
| Własne nagrania szerszeni | Projekt trwał jesienią, poza sezonem szerszeni. |
| Przesyłanie dźwięku przez LoRa i analiza na serwerze | Limit 1% czasu nadawania w EU868 to ok. 36 s na godzinę. Na SF7 daje to kilka sekund skompresowanego dźwięku na godzinę, więc LoRa przenosi tylko zdarzenia i status. |
| „Norma statystyczna” jako trzecie źródło oceny ula | Dublowała autoenkoder i komplikowała system; zostały dwa źródła. |
| CNN na spektrogramie (TensorFlow Lite Micro, Edge Impulse) | Wymaga dużo danych, których nie mieliśmy, i znacznie większego modelu. Przy ręcznie zaprojektowanych cechach wystarcza MLP w czystym C. |
| Model testowy „klaśnięcie” (MLP 12-16-8-1, [`vespaguard_ul_tinyml/`](../vespaguard_ul_tinyml/)) | Służył do sprawdzenia toru. Uczony tylko na danych syntetycznych, na prawdziwym mikrofonie dawał p = 0,00 (różnica domen). Wniosek przeniesiony do szerszenia: prawdziwe nagrania, augmentacja toru audio, test na nagraniach spoza treningu. |
| Alarm po samej głośności (próg dB) | Reaguje na każdy głośny dźwięk; został jako wersja zapasowa [`vespaguard_ul_demo/`](../vespaguard_ul_demo/). |
| Pierwsza wersja detektora tylko na danych syntetycznych | 0% wykryć prawdziwego szerszenia (był cichy i zagłuszony ulicą). Poprawki: hałas uliczny i niski stosunek sygnału do szumu w danych, normalizacja cech, nagranie DAFA nr 1 w treningu. |
| Sceny z szerszeniem całkiem zagłuszonym przez tło | Powodowały fałszywe alarmy na samym szumie (błędne etykiety). Ustawiliśmy minimalny poziom szerszenia: tło najwyżej 6 dB głośniejsze. |

## Źródła

- [Barrois/Detecteur-ESP32-Cam-Blob-Detector](https://github.com/Barrois/Detecteur-ESP32-Cam-Blob-Detector): nagrania szerszenia DAFA użyte do treningu i testu
- [Hall i in. 2025, nagrania szerszenia przy wylotku (Figshare)](https://doi.org/10.6084/m9.figshare.24975117): sprawdzane przy douczaniu
- [buzzOmeter, Skowron Volponi i in. (Zenodo 8365112)](https://doi.org/10.5281/zenodo.8365112): owady w locie, pomiar f0 szerszenia europejskiego
- [iNaturalist](https://www.inaturalist.org/): nagrania pszczół, trzmieli i os (licencje CC), sprawdzane przy douczaniu
- [To bee or not to bee (Zenodo)](https://zenodo.org/record/1321278): Nolasco i Benetos 2018, pszczoły kontra tło
- [Audio-based identification of beehive states, NU-Hive (Zenodo)](https://zenodo.org/record/2667806)
- [BeeTogether 2024 (PMC)](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC11435449/): słabe przenoszenie modeli między ulami
- [scikit-learn MLPClassifier](https://scikit-learn.org/stable/modules/generated/sklearn.neural_network.MLPClassifier.html)
