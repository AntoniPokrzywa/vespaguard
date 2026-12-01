# Bilans energii węzła przy ulu (szacunek z kart katalogowych)

Autor: Jakub Żak (magyar).

Węzeł przy ulu zużywa ok. 5,9 Wh na dobę (zakres 4,6–10,7 Wh), a akumulator wystarcza na ok. 6,5 doby bez słońca. To obliczenia z kart katalogowych, a nie pomiar. Węzeł działa cały czas, bez usypiania.

## Pobór prądu elementów

Wartości w trzech wariantach: optymistyczny / nominalny / pesymistyczny.

| Element | Pobór [mA] | Na czym opiera się szacunek |
| --- | --- | --- |
| XIAO ESP32-S3: CPU aktywny, Wi-Fi wyłączone, PSRAM, I2S | 27 / 35 / 50 | 27 mA to pomiar Seeed dla płytki w trybie modem-sleep, czyli z działającym CPU i wyłączonym radiem ([Qoitech](https://www.qoitech.com/?p=19961)). Dodatkowy pobór na PSRAM, I2S i obliczenia to założenie. |
| SX1262: ciągły nasłuch (kod po każdej wysyłce wraca do odbioru) | 4,6 | prąd odbioru według [Semtech](https://www.semtech.com/products/wireless-rf/lora-transceivers/sx1262) |
| SX1262: nadawanie +14 dBm | ok. 0,002 średnio | 90 mA według [karty modułu](https://www.mouser.com/datasheet/2/743/LPRS_11172023_eRIC_SX1262_HCI_DS_v1-3367738.pdf) × ok. 41 ms na ramkę × ok. 54 ramki na dobę (24 statusy + alarmy z ponowieniami) |
| Mikrofon ICS-43434 | 0,23 / 0,23 / 0,49 | Przy 16 kHz mikrofon pracuje w trybie low-power i pobiera 230 µA. W trybie high-performance pobiera 490 µA ([karta](https://www.farnell.com/datasheets/2632666.pdf)). |
| Karta microSD: spoczynek + zapis CSV co 1 s i WAV przy alarmie | 0,2 / 1 / 20 | W spoczynku ok. 0,2 mA. Część kart po `SD.begin()` pobiera kilkadziesiąt mA aż do pierwszego zapisu ([pomiary](https://neurotechhub.wustl.edu/?p=1727)). |
| **Razem po stronie 5 V** | **32 / 41 / 75** | XIAO jest zasilane z wyjścia 5 V. Regulator liniowy na płytce przepuszcza ten sam prąd. |

**Od 5 V do akumulatora:** przetwornica Waveshare ma sprawność ok. 86% i sama pobiera do 2 mA. Sprawność ładowania z panelu to ok. 78% ([Waveshare](https://www.waveshare.com/product/modules/others/solar-power-manager-b.htm)).

**Akumulator:** 4 ogniwa Samsung INR18650-35E połączone równolegle, każde min. 3350 mAh przy 3,6 V ([karta](https://git.wmi.amu.edu.pl/s442333/EmpatycznyRobot_v2/raw/branch/master/datasheets/SAMSUNG-INR18650-35E.pdf)). Razem ok. 48 Wh. Przyjmujemy, że wykorzystamy 80%, czyli ok. 38,6 Wh.

| Wariant | Prąd 5 V | Moc z akumulatora | Energia na dobę | Praca bez słońca |
| --- | --- | --- | --- | --- |
| optymistyczny | 32 mA | 194 mW | 4,6 Wh | ok. 8,4 doby |
| nominalny | 41 mA | 245 mW | 5,9 Wh | ok. 6,5 doby |
| pesymistyczny | 75 mA | 444 mW | 10,7 Wh | ok. 3,6 doby |

## Energia z panelu 10 W

Panel 10 W pokrywa nominalne zużycie w każdym miesiącu. Najmniej energii daje w grudniu: 9,8 Wh na dobę. To więcej niż zużycie nominalne (5,9 Wh), ale mniej niż pesymistyczne (10,7 Wh).

Obliczenie: 10 W × nasłonecznienie miesięczne dla Krakowa ([eu-solar-calculator](https://eu-solar-calculator.vercel.app/poland/krakow)) / liczba dni × 0,78 (sprawność ładowania) × 0,85 (temperatura, zabrudzenie, ustawienie panelu – założenie).

| Miesiąc | Nasłonecznienie [kWh/m² w miesiącu] | Energia do akumulatora [Wh na dobę] |
| --- | --- | --- |
| styczeń | 51 | 10,9 |
| luty | 67 | 15,9 |
| marzec | 115 | 24,6 |
| kwiecień | 144 | 31,8 |
| maj | 155 | 33,1 |
| czerwiec | 161 | 35,6 |
| lipiec | 171 | 36,6 |
| sierpień | 161 | 34,4 |
| wrzesień | 131 | 29,0 |
| październik | 100 | 21,4 |
| listopad | 56 | 12,4 |
| grudzień | 46 | 9,8 |

W sezonie szerszeni (lipiec–październik) panel daje kilkukrotnie więcej energii, niż węzeł zużywa. Ryzykowne są tylko grudzień i styczeń w wariancie pesymistycznym oraz serie pochmurnych dni. Wtedy akumulator wystarcza na 3,6–8 dób. Wartości miesięczne to średnie: pojedyncze pochmurne dni dają znacznie mniej.

## Do zrobienia

- **Zmierzyć prąd** na wyjściu 5 V (multimetr szeregowo) w trzech stanach: sam nasłuch, zapis WAV, nadawanie LoRa. Największa niepewność to prąd ESP32-S3 i karty SD.
- **Podłączyć pomiar napięcia akumulatora do ADC.** `readBatteryMv()` zwraca dziś stałą 3800 mV.
- **Możliwe oszczędności:**
  - usypianie radia między wysyłkami (dom nie wysyła nic poza ACK) daje ok. 4,6 mA, czyli ok. 11% zużycia;
  - obniżenie taktowania CPU do 80 MHz powinno dać kolejne kilka mA, bo model liczy tylko ok. 13 ms na sekundę.
