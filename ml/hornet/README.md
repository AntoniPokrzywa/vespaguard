# VespaGuard – detektor szerszenia (trening)

Pipeline (wszystko w Pythonie: numpy, scipy, scikit-learn; ffmpeg do wczytywania mp3):

1. `gen.py` – generator scen akustycznych: szerszeń (f0 95–150 Hz), pszczoły (f0 180–290 Hz),
   inne (mowa, muzyka, suszarka, wentylator, odkurzacz, mucha, komar, silnik, ulica, wiatr, ptaki,
   świerszcze, brum sieci, szum) + augmentacja toru audio (losowe pasmo przenoszenia,
   rezonanse obudowy, przesterowanie, pogłos, szum i mikrofon ESP32).
2. `feat.py` – cechy okna ~1 s (identyczne jak w `hornet_detector.h` na ESP32):
   FFT 2048 co 1024 próbki, 16 ramek → profil harmoniczności dla 24 kandydatów f0 85–320 Hz
   (od 2. harmonicznej) + 2 maksima, kształt widma w 12 pasmach, udział pasma 60–2000 Hz, zmienność głośności = 40 cech
   (wynik ablacji: wariant profilu od 1. harmonicznej był nadmiarowy, patrz `docs/model_ml.md`).
3. `train.py 3000` – buduje zbiór treningowy: 3000 scen z generatora na klasę + prawdziwe nagrania z
   `../data_real/{inne,pszczola,szerszen}/*` (każde ×12 z losową augmentacją toru audio);
   `data_real/inne/` – nagrania mowy i nucenia jako trudne negatywy.
4. `fit.py 64,32` – trening MLP 40-64-32-3 (scikit-learn, Adam, ReLU, softmax), testy.
5. `evalreal.py model.pkl`, `evalneg.py model.pkl` – test na prawdziwym szerszeniu (nagranie DAFA nr 2,
   nieużyte w treningu) i fałszywe alarmy na długich nagraniach "nie-szerszeń".
6. `export.py model.pkl ../../vespaguard_ul_szerszen/hornet_model.h` – wagi do C + wektor testowy Python vs C.

Douczanie na nowych nagraniach: wrzuć pliki do `data_real/<klasa>/` i powtórz kroki 3–6.

## Umiejscowienie w repozytorium
Katalogi `ml/`, `pc_test/` i `tools/` leżą w katalogu głównym repo obok `vespaguard_ul_szerszen/`.
Dane (`data_raw/`, `data_real/`, `ml/hornet/data.npz`) są generowane lokalnie i nie trafiają do repo.
Test zgodności C vs Python: `g++ -O2 -std=c++17 -D_USE_MATH_DEFINES -o parity tools/parity.cpp && ./parity ml/hornet/test_dafa2.raw`
(plik `test_dafa2.raw` i wzorzec `test_dafa2_ref.txt` tworzy `export.py`).
