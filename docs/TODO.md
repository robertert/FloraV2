# TODO

Stan na 1.01.2027. Wyniki testów: [`DZIENNIK_TESTOW.md`](DZIENNIK_TESTOW.md).

## Do sprawdzenia na robocie

- [ ] Dead-man: wyłączyć WiFi w trakcie jazdy i zmierzyć czas do zatrzymania, 3 razy.
- [ ] Podlewanie: decyzja dopiero po wsiąknięciu (poprawione w kodzie 31.12).
- [ ] Szukanie słońca w ogrodzie: progi `contrast_min` 0,55 i 15 000 lx, także latem.
- [ ] Margines obszaru 500 mm (test N-02 był przy 400 mm).
- [ ] Trawa: nastawy regulatora prędkości, średnica i rozstaw kół, poślizg.
- [ ] Pobór prądu po przywróceniu usypiania procesora kamery przeszkód.
- [ ] Inklinacja pola dla ogrodu (`FLORA_HEAD_MAG_INCL_DEG`, dziś 66,5 dla Krakowa).
- [ ] Reset przyciskiem BOOT (10-30 s) i przekazanie WiFi z bryły do głowicy.

## Znane usterki

- Czujnik temperatury akumulatora (DS18B20) gubił odczyty, prawdopodobnie luźny styk.
- Bryła startowała z `power_on` po wyłączaniu masztu w teście N-05, przyczyna nieznana.
- Kamera przeszkód zatrzymuje robota także przed wolnym miejscem.
- Tylny czujnik odległości wykrywa przeszkodę z opóźnieniem.
- Obudowa nie jest szczelna na łączeniach.

## Następna wersja płytki głowicy

- RST multipleksera I2C (TCA9548A) na wolny GPIO. Dziś jest niepodłączony, więc
  zwarty kanał blokuje całą magistralę i pomaga tylko odcięcie zasilania.
- Złącza z zatrzaskiem dla VEML7700 i BME280, bo SCL leży obok GND.

## Dalszy rozwój

- **Stan naładowania z ładunku, nie z napięcia.** INA226 mierzy tylko pobór robota,
  bo ładowarka jest podłączona przed nim. Potrzebny drugi INA226 albo bocznik na
  przewodzie akumulatora.
- **Kolejne zabezpieczenia napędu:** żyroskop kontra odometria (poślizg, luźna
  przekładnia), słabnący silnik, przegrzanie (I2t), różnica między kołami.
- **Skan palików celowany:** obrót tylko w stronę znanych palików zamiast pełnego koła.
- **Stan misji w pamięci RTC,** żeby przetrwał głęboki sen.
- **Zrzut awarii** do flash i skrót przez MQTT po restarcie.
- **Dawka światła w ciągu dnia** zależna od gatunku rośliny, mapa nasłonecznienia,
  pogoda w decyzji o podlewaniu, powiadomienia.

Przed przekazaniem robota innej osobie trzeba zmienić jego hasło na serwerze.
