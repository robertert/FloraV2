# Dziennik testow

Dokumentacja projektu: przeglad po angielsku w [`README.md`](../README.md), architektura w [`ARCHITEKTURA.md`](ARCHITEKTURA.md).

Co bylo testowane, w jakich ustawieniach, co wyszlo i co z tego wynika.
Najnowsze wpisy na gorze. Listy kontrolne do odhaczania sa w
[`TESTY_RECZNE.md`](TESTY_RECZNE.md) - tu jest historia.

**Dane.** Telemetria lezy w InfluxDB na serwerze (Grafana). Przejazdy
z tego dziennika sa dodatkowo zrzucone do `testy/<data>-<nazwa>/`, po
jednym CSV na temat (`pose*.csv` warianty filtra, `tags.csv`, `attitude.csv`,
`mag.csv`, `drive.csv`, `log.csv`, ...). Z logow wycinana jest nazwa sieci
WiFi i adresy IP. Zrzut nowego przejazdu (czasy w UTC):

```sh
export GRAFANA_URL=https://<serwer>
export GRAFANA_TOKEN_FLORA=<token>     # nie do repo
tools/telemetry/export_run.py 2026-11-22T17:34:00Z 2026-11-22T17:39:30Z testy/2026-11-22-plansza/3-...
```

**Uklad wspolrzednych** (tele/pose): +x do przodu robota przy zerowaniu,
+y w lewo, kurs dodatni w lewo (CCW). Punkt (0, 0) to srodek osi kol
w chwili `pose_reset`.

**Warianty filtra** (liczone rownolegle na tych samych danych, hub_nav.h):
`pose` pelny (odometria + kurs glowicy + slonce + znaczniki),
`pose_odom` sama odometria, `pose_odom_tags` odometria + znaczniki,
`pose_head` odometria + kurs glowicy, `pose_head_sun`, `pose_no_odom`.

---

## 2026-11-22 - plansza 2,5 x 2 m, znacznik, magnetometr, rozstaw kol

### Stanowisko

- Plansza 2,5 m (lewo-prawo) x 2 m (przod-tyl), kratka 0,5 m, w pomieszczeniu.
  (0, 0) 1 m od lewego i 1 m od przedniego boku. Rogi: x od -1000 do +1000,
  y od -1500 (prawy bok) do +1000 (lewy bok).
- Znacznik tag36h11, id 0, wydruk 152 mm, srodek 40 cm nad podloga,
  48,5 cm za przednim bokiem planszy: w mapie (1485, 0).
- Kamera znacznikow na glowicy (obiektyw 68 st), 83 cm nad podloga,
  ok. 10 cm przed osia kol (zmierzone na oko).
- Bryla na tymczasowym ESP bez WiFi (uszkodzone, patrz nizej), MQTT przez
  tunel UART do glowicy (`hub_tunnel.c`, galaz `tymczasowy-tunel`).
  Telemetria w tunelu ograniczona do 1 wiadomosci na temat na sekunde.

### Ustawienia w chwili przejazdow

| Klucz                    | Wartosc                                     | Uwagi                               |
| ------------------------ | ------------------------------------------- | ----------------------------------- |
| `cam_x_mm` / `cam_y_mm`  | 100 / 0                                     | na oko, do dokladnego pomiaru       |
| `cam_yaw_deg`            | -1,6                                        | znacznik na osi przy (0, 0)         |
| `cam_h_mm` / `tag_h_mm`  | 830 / 400                                   | odleglosc pozioma z ukosnej         |
| `FLORA_HEAD_TAG_SIZE_MM` | 152                                         | TYMCZASOWO, docelowo 300            |
| `FLORA_HEAD_TAG_MIRROR`  | 1                                           | kamera glowicy daje obraz lustrzany |
| znacznik w mapie         | `0 1485 0`                                  |                                     |
| `track_mm`               | 390 (przejazdy 1-2), **384,7** (przejazd 3) | z `track_cal`                       |
| `site_lat` / `site_lon`  | miejsce testu (nie Krakow)                  |                                     |
| `mag_decl`               | 6,1 E                                       | NOAA                                |

### Zdarzenia i poprawki po drodze

- **ESP bryly uszkodzone** (21.11, przy przykrecaniu masztu, najpewniej
  wyladowanie): 3V3 na plytce 3,15-3,2 V przy 4,92 V na wejsciu, brownout
  przy starcie WiFi, bez WiFi dziala stabilnie. Obejscie: tunel MQTT przez
  glowice. Do wymiany.
- **Lewe kolo tylko do przodu** - luzny przewod DIR, nie ESP.
- **Kamera glowicy lustrzana**: znacznik nie dekodowal sie wcale; po
  odbiciu lewo-prawo id 0, decision_margin 134. Poprawka `FLORA_HEAD_TAG_MIRROR`.
- **Pamiec glowicy**: AprilTag zjadal wewnetrzny RAM (wolne 6 kB, minimum 0),
  padalo TLS i MQTT. TLS i zwykle malloc do PSRAM (`node/sdkconfig.defaults`):
  wolne 153 kB, minimum 78 kB.
- **Skok kursu glowicy o 154 st** (przejazd 1, punkt 5): glowica bez
  zakotwiczenia przestawila kurs na zaklocony magnetometr, bryla po 10
  odrzuceniach przyjela go sila i pelny filtr odjechal o metr. Poprawki:
  skok kursu glowicy bez obrotu w zyroskopie przesuwa tylko b, blokada
  kursu przy dzialajacym zyroskopie tez (flora_nav, test hostowy na tym
  przypadku); glowica startujaca bez magnetometru zostaje przy kursie
  wzglednym do `mag_cal`. Sprawdzone na zywo: po `mag_cal` skok -154,7 st
  przeszedl do b, poza bez zmian.

### Kalibracje (katalogi `2a-...`, `3a-...`)

- **Poziom** (`level_cal auto`): przekrzywienie plytki -0,79 / 0,43 st
  (wczesniej 2,05 / -5,09 - glowica byla przekrecana).
- **Magnetometr** (`mag_cal auto 40`, na (0, 0)): 400 probek, 12/12 sektorow,
  osie 1,07, rozrzut 3,8%, hard iron (-15,6; 14,9; -40,3) uT, pole poziome
  19,9 uT, inklinacja -66,6 st.
- **Rozstaw kol** (`track_cal 3`): w lewo 384,2 mm, w prawo 385,3 mm,
  wynik **384,7 mm** (bylo domyslne 390, czyli +1,4%).

### Przejazdy

Trasa: maly kwadrat po kratce 0,5 m (przod, prawo, tyl, tyl, lewo, przod),
w przejazdach 2-3 dalej rog (1000, 1000) i koniec (-500, 1000). Postoj
ok. 15 s w punkcie, przodem do znacznika. Blad = odleglosc od naroznika
kratki [mm]; samo ustawienie robota na kratce to ok. +-2-3 cm.

**Przejazd 1** - bez magnetometru (kurs glowicy wzgledny), rozstaw 390,
przed poprawka skokow kursu. 22.11, 02:50-03:02 CET.

| Punkt        | Odometria | Odom + znacznik | Pelny                            |
| ------------ | --------- | --------------- | -------------------------------- |
| (500, 0)     | 34        | 35              | 35                               |
| (0, -500)    | 35        | 41              | 41                               |
| (-500, -500) | 25        | 43              | 43                               |
| (-500, 0)    | 6         | 11              | **ok. 820** (skok kursu glowicy) |
| (0, 0)       | 59        | 49              | **ok. 1240**                     |

**Przejazd 2** - magnetometr po kalibracji, rozstaw 390. 18:17-18:25 CET.

| Punkt         | Odometria | Odom + znacznik | Odom + glowica | Pelny  |
| ------------- | --------- | --------------- | -------------- | ------ |
| (500, 0)      | 35        | 46              | 35             | 47     |
| (0, -500)     | 49        | 35              | 79             | 74     |
| (-500, -500)  | 48        | 71              | 8              | 14     |
| (-500, 0)     | 7         | 18              | 47             | 49     |
| (0, 0)        | 38        | 32              | 52             | 60     |
| (1000, 1000)  | 52        | 72              | 136            | 161    |
| (-500, 1000)  | 146       | 105             | 55             | 46     |
| kurs na koncu | -23,5 st  | -21,6 st        | -0,3 st        | 0,8 st |

**Przejazd 3** - magnetometr, rozstaw **384,7**. 18:34-18:39 CET.

| Punkt         | Odometria | Odom + znacznik | Odom + glowica | Pelny  |
| ------------- | --------- | --------------- | -------------- | ------ |
| (500, 0)      | 37        | 82              | 33             | 81     |
| (500, -500)   | 59        | 38              | 58             | 48     |
| (0, -500)     | 63        | 41              | 51             | 38     |
| (-500, -500)  | 66        | 65              | 38             | 57     |
| (-500, 0)     | 92        | 23              | 88             | 38     |
| (0, 0)        | 73        | 49              | 56             | 30     |
| (1000, 1000)  | 36        | 21              | 153            | 86     |
| (-500, 1000)  | 49        | 41              | 67             | 74     |
| **srednio**   | **59**    | **45**          | **69**         | **56** |
| kurs na koncu | -2,8 st   | -4,5 st         | 3,9 st         | 0,2 st |

### Wnioski

1. **Rozstaw kol** byl glowna przyczyna bledu kursu odometrii: -23,5 st na
   koncu trasy przy 390 mm, -2,8 st przy 384,7 mm.
2. **Odometria + znacznik** najlepsze (srednio 4,5 cm), tyle co dokladnosc
   ustawienia robota. Znacznik pomaga tylko w kadrze - w tylnej czesci
   planszy i tylem do niego wariant zachowuje sie jak sama odometria.
3. **Magnetometr w pomieszczeniu**: powstrzymuje narastajacy blad kursu
   (koniec przejazdu 2: pelny 46 mm, odometria 146 mm), ale lokalnie ciagnie
   kurs o kilka stopni - w rogu (1000, 1000) w obu przejazdach odom + glowica
   myli sie o 14-15 cm. Glowica sama oznaczyla tam pole jako zaklocone.
4. **Znaczniki przesuwaja pozycje o ok. 3-5 cm do tylu** wzgledem kratki -
   najpewniej `cam_x_mm` zmierzone na oko albo odleglosc znacznika.
5. Jeden znacznik nie wyznacza kursu: kurs i y wymieniaja sie miedzy soba,
   gdy kurs z glowicy jest slaby. Potrzebny drugi znacznik w innym kierunku.

### Strojenie PID predkosci kol (katalog `4-strojenie-pid`, 19:01-19:10 CET)

Na planszy, na kolach (bez podnoszenia robota). Przebieg `tele/pid` przez
tunel w pelnym tempie (zwolniony z limitu 1/s).

- **Prog ruszania** (tryb pwm, moc 5-9%): ok. 2,6 mm/s na 1% mocy, kola
  stoja ponizej ok. 2,5-3% -> `pid_ks` 3. Prawe kolo ok. 15-20% wolniejsze
  od lewego przy tej samej mocy.
- **Sam feedforward** (`pid_kff` 0,38, kp = ki = 0), skok 150 mm/s przez 3 s:
  lewe 155, prawe 141 mm/s przy 60% mocy - kff trafione (srednio 148),
  roznica kol 9%.
- **kp 0,15, ki 0,4**: szczyt lewe +7%, prawe +3% (calka nabiera bledu na
  rampie 300 mm/s^2), po ok. 1 s oba 152-153 mm/s, na koncu skoku +1-1,5%.
  Roznica kol wyrownana calka (ok. 4% mocy wiecej na prawe). Jazda
  strzalkami w pid: 13,5 i 50 mm/s trzymane +-1 mm/s, zmiana kierunku
  kola w skrecie ok. 0,3 s bez szarpania.
- Nastawy zostaja: **kp 0,15, ki 0,4, kd 0, kff 0,38, ks 3**, `pid_acc` 300,
  `pid_vmax` 150. Na stale do `FLORA_PID_*_DEFAULT` po tescie na trawie
  z pelnym zbiornikiem.

### Pilot - jazda do punktu (katalog `5-pilot-goto`, 19:12-19:16 CET)

`pilot_en` 1, `cmd/goto` od (0, 0) po kolei: (500, 0), (500, -500),
(1000, 1000), (-1000, -1000). Wszystkie zakonczone `done`, bez braku
postepu i bez limitu czasu. Predkosc 62-65 mm/s (zapas na skret ponizej
`pid_vmax`), obroty w miejscu do 153 st, kurs w jezdzie +-5 st.

| Cel            | Obrot   | Jazda | Stanal (filtr) | Do celu |
| -------------- | ------- | ----- | -------------- | ------- |
| (500, 0)       | -       | 8 s   | (442, 3)       | 58 mm   |
| (500, -500)    | -81 st  | 7 s   | (492, -442)    | 59 mm   |
| (1000, 1000)   | +151 st | 24 s  | (978, 946)     | 59 mm   |
| (-1000, -1000) | +153 st | 42 s  | (-962, -954)   | 59 mm   |

- Staje ok. 6 cm przed celem przez tolerancje dojazdu `p_tol_mm` 60.
  Po zmianie na **20** trafia w punkty "w ramach przyblizenia" (ocena na
  oko, bez pomiaru tasma).
- Warianty filtra w (-1000, -1000) roznia sie o kilka cm (pelny -966/-954,
  odometria -918/-944, odom + znacznik -858/-1003) - dokladnosc nawigacji
  ograniczona dokladnoscia pozycji (ok. 4-6 cm z przejazdow 1-3).

### Do zrobienia po tych testach

- [ ] nastawy PID na trawie z pelnym zbiornikiem, potem jako domyslne
- [ ] pilot: zmierzyc tasma, gdzie robot fizycznie staje, przy `p_tol_mm` 20
- [ ] opcjonalnie `pid_vmax` ok. 220 (silniki daja ok. 240 mm/s) - pilot
      ok. 135 mm/s zamiast 65
- [ ] `cam_x_mm` zmierzyc z dokladnoscia do 1 cm
- [ ] drugi znacznik (lewy albo tylny bok planszy)
- [ ] sprawdzic na nagranych danych podloge niepewnosci kursu glowicy
      (`head_sigma_floor_deg`, dzis 4 st) - 8-10 st w pomieszczeniu?
- [ ] tunel: `tele/boot` bryly nie przechodzi (dluzszy niz 512 B)
- [ ] po wymianie ESP bryly: `TEST_MQTT_PRZEZ_GLOWICE 0`, lacze bryla-glowica
      z powrotem 57600 (`hub_links.c`, `head_links.c`), moc WiFi 20 dBm
      w lokalnym `hub/sdkconfig`, `FLORA_HEAD_TAG_SIZE_MM` 300 przy palikach,
      `FLORA_HEAD_CAM_NET_DEFAULT` 0

## 2026-12-24 - obudowa docelowa, w pokoju

### PID predkosci kol na podlodze (`cmd/pid_step`, 15:16-15:24 CET)

- Nastawy: **kp 0,2, ki 1,2, kd 0, kff 0,44, ks 13**, `pid_acc` 300, `pid_vmax`
  150, wpisane jako `FLORA_PID_*_DEFAULT`. ks i kff z dopasowania do 238
  probek jazdy ustalonej 30-150 mm/s.
- Jedna seria koncowa, wartosci lewe / prawe:

| Zadana [mm/s] | Szczyt      | Druga polowa proby [mm/s] |
| ------------- | ----------- | ------------------------- |
| 30            | -4% / +5%   | 28,5 / 31,1               |
| -30           | +13% / +11% | -31,3 / -30,4             |
| 75            | +12% / +7%  | 77,2 / 77,2               |
| -75           | -1% / +2%   | -72,5 / -75,0             |
| 120           | +5% / +4%   | 119,1 / 122,6             |
| -120          | +8% / +7%   | -119,1 / -119,4           |

- Najwyzszy prad w serii 1,34 A.
- Czesc prob zrywal straznik bez powodu w `reasons`: publikacja MQTT stala
  w jego petli i przeterminowywala werdykt. Wysylanie przeniesione do
  osobnego zadania, do sprawdzenia na robocie.
- [ ] powtorzyc na trawie

## 2026-12-25 - N-01, okrazenie 5 m w pokoju (`testy/2026-12-25-n01/1.log`)

Firmware `hub-v0.31.0`, `head-v0.12.0`. Trasa (0,0) - (1000,0) - (1000,1500) -
(0,1500) - (0,0), dwa paliki na x = 2000. Tasma (zgrubnie, y przyjete jak cel):

| Punkt        | Tasma x                  | Pelny filtr przed palikiem: blad | Po zmianie filtra (odtworzenie) |
| ------------ | ------------------------ | -------------------------------- | ------------------------------- |
| (1000, 0)    | 1000                     | 54 mm                            | 54 mm                           |
| (1000, 1500) | 1100                     | 137 mm                           | 50 mm                           |
| (0, 1500)    | 250                      | 194 mm                           | 88 mm                           |
| (0, 0)       | 150, kat kilka st w lewo | 163 mm                           | 60 mm                           |

- Kompas w pokoju myli sie o 10-20 st zaleznie od miejsca, a kontrola pola
  zwykle tego nie widzi. Zyroskop i kola pokazuja luk, gdy kompas "prosto".
- Zmiana: `full` bierze obrot z zyroskopu, `head_sigma_floor_deg` 4 -> 40.
  Dobrane na tym jednym nagraniu; potwierdzic nowymi przejazdami.

### Okrazenie 2, `hub-v0.32.0` (`testy/2026-12-25-n02/1.log`)

Blad = pozycja robota po dojezdzie, przed poprawka z palika, wzgledem tasmy.
"Poprzedni filtr" to odtworzenie tego samego nagrania starym kodem.

| Punkt        | Tasma [mm]     | Robot [mm]             | Blad  | Poprzedni filtr |
| ------------ | -------------- | ---------------------- | ----- | --------------- |
| (1000, 0)    | (1040, 0)      | (983, 12)              | 58 mm | 72 mm           |
| (1000, 1500) | (1080, 1470)   | (1003, 1470)           | 77 mm | 227 mm          |
| (0, 1500)    | (-30, 1540)    | (3, 1490)              | 60 mm | 113 mm          |
| (0, 0)       | (70, 0), kat 0 | (-17, 26), kat -3,4 st | 91 mm | 210 mm          |

- Kryterium 100 mm i 5 st spelnione; po paliku na koncu (90, -33), 1,3 st: 39 mm.
- Zaklocenie: przed punktem 3 na chwile wypadlo kolo, `goto` wyslane drugi raz.
  Sama odometria skonczyla ok. 1,8 m od prawdy.

### Okrazenie 3, `hub-v0.32.0` (`testy/2026-12-25-n02/2.log`)

Bez zaklocen; na starcie palik 2 widoczny, poza po 30 s (5, -4), -1,5 st.

| Punkt        | Tasma [mm]                                    | Robot po dojezdzie | Blad   | Po ok. 10 s z palikiem | Blad  |
| ------------ | --------------------------------------------- | ------------------ | ------ | ---------------------- | ----- |
| (1000, 0)    | (970, 30)                                     | (972, 0)           | 30 mm  | -                      | -     |
| (1000, 1500) | (1070, 1520)                                  | (1000, 1491)       | 76 mm  | -                      | -     |
| (0, 1500)    | (100, 1590)                                   | (28, 1513)         | 105 mm | (120, 1541)            | 53 mm |
| (0, 0)       | (30, -30), kat 3 st (strona do potwierdzenia) | (-11, -9), -2,9 st | 46 mm  | (63, -40), 2,3 st      | 34 mm |

- Stary filtr na tym nagraniu konczy 225 mm od tasmy, nowy 41 mm.
- `2.log` nie mial naglowka (nagrywanie bylo juz wlaczone); `2_naglowek.log` to
  ta sama tresc z linia V/P/M z `1.log`.
- T-08: odtworzenie daje poze koncowa robota: (90, -31) i (68, -45) mm,
  roznica do kilku mm.

### N-01, 3 okrazenia bez resetu, `hub-v0.33.0` (`testy/2026-12-25-n02/10.log`, `n01.csv`)

`hub-v0.33.0` po kazdym `goto` obraca robota na palik i poprawia poze (`p_fix 1`),
wiec okrazenia 1-3 powyzej to wyniki "bez poprawki" i nie licza sie do serii.
Trasa (0,0) - (1000,0) - (1000,1500) - (200,1500) - (0,0), 4,8 m. Tasma na (0,0).

| Droga  | Tasma x, y, kat | Robot po `goto` | Blad          | Poprawka z palika na (0,0) | Same kola: blad |
| ------ | --------------- | --------------- | ------------- | -------------------------- | --------------- |
| 4,8 m  | 0, -30, 0       | 10, 1, -3,9     | 33 mm, 3,9 st | 70 mm                      | ok. 0,44 m      |
| 9,6 m  | 0, -40, 0       | 9, 3, -3,9      | 44 mm, 3,9 st | 71 mm                      | ok. 0,73 m      |
| 14,4 m | 0, -40, 0       | 10, 3, -3,9     | 44 mm, 3,9 st | 54 mm                      | ok. 1,1 m       |

- Kryterium (100 mm, 5 st, blad nie rosnie z droga) spelnione. 262 odczyty
  palikow, 0 odrzuconych. Tasma zaokraglona do ok. 1 cm.
- Blad jest staly: y ok. 4 cm i kat 3-4 st, zawsze w te sama strone. Pasuje do
  `cam_yaw_deg` za malego o ok. 2 st (8 zamiast 6). Nie zmieniac w trakcie serii.
- Przejazd 4,8 m z resetem (`11.log`): tasma (0, -25), 0 st; robot (9, 5), -2,7 st;
  blad 31 mm i 2,7 st, same kola ok. 0,19 m.
- Drugi przejazd 4,8 m z resetem (`12.log`): tasma (0, -25), 0 st; robot (8, 4),
  -2,6 st; blad 30 mm i 2,6 st, same kola ok. 0,27 m.
- **N-01 zaliczone (26.12.2026):** 3 x 4,8 m: 33, 31, 30 mm i 3,9, 2,7, 2,6 st;
  1 x 14,4 m: 44 mm i 3,9 st.

### F-02 T, 20 dojazdow `goto`, `hub-v0.33.0` (26.12.2026, `testy/2026-12-26-f02/`)

- **Dojechal 20 z 20**, bez ponawiania, jedna seria bez resetu pozy, 19,6 m w linii prostej.
- Od celu wg robota: srednio 24, najwiecej 30 mm. Wg tasmy (5 rogow): srednio 61,
  najwiecej 86 mm. Blad pozycji (robot - tasma): srednio 51, najwiecej 79 mm.
- Czas dojazdu srednio 49 s (30-157 s), razem z poprawka z palika.
- Objazdy z logu robota: 19 w 7 dojazdach, z tego 11 w dojezdzie 4 (157 s) i 3 w 14.
  Kolumna `avoids` w `f02.csv` jest zanizona: pilot zeruje licznik przed `done`
  (skrypt poprawiony po tescie).
- Nagranie `1.log` pelne: 72325 taktow, 0 luk, 0 zlych linii.
- Przy starcie `brak DS18B20 na GPIO41`: temperatura baterii niedostepna.

### N-02 T, granica obszaru, `hub-v0.33.0` (26.12.2026, `testy/2026-12-26-n02/`)

Obszar x -400..1400, y -400..1900 mm, margines srodka osi 400 mm.

- **Odmowy 6 z 6** (4 cele 300 mm od granicy, 2 poza obszarem), kazda z powodem
  "poza obszarem" w logu, robot stal.
- **Dojazdy 4 z 4** do celow 500 mm od granicy, czyli przejazd wzdluz niej.
- Zapas obrysu do granicy: na postoju wg tasmy 134, 104, 111, 202 mm; w jezdzie wzdluz
  granicy (nagranie, 20 ms) co najmniej 108 mm. 48 mm wyszlo na punkcie startu,
  gdzie tyl stoi ok. 55 mm od granicy. Obszar ani razu nie przekroczony.
- Blad pozycji (robot - tasma): 31, 24, 60, 22 mm, mniejszy niz zapas.
- 9 objazdow, 8 w drodze (200, 1400) - (100, 100).

Falszywe przeszkody (decyzja 26.12: zostaje, robot i tak dojezdza): w F-02 i N-02 razem 28 zatrzyman
przed "przeszkoda". W co najmniej 9 kamera wskazala miejsce, przez ktore robot w tym
samym tescie przejechal. Dalmierz B pokazywal tam zwykle 0,8-2,5 m wolnego.

### N-03 T, karton na drodze, `hub-v0.33.0` (26.12.2026, `testy/2026-12-26-n03/`)

Objazdy wylaczone (`p_avoid_n 0`), progi: przod 350, tyl 300 mm. Odleglosc z tasmy.

- **Bez kontaktu 10 z 10**, falszywych alarmow (postoj za daleko) 0.
- Przodem (`goto`, 7 prob, karton na wprost, skosem, przesuniety o 15 i 25 cm):
  350, 280, 330, 350, 340, 300, 350 mm, srednio 329. Zatrzymala kamera.
- Tylem (jazda reczna 75 mm/s na kolo zadane, 3 proby): 200, 260, 100 mm.
- Proba 8 ma w `n03.csv` "NIE STANAL", bo karton stal ok. 101 cm za robotem i w tej samej
  chwili minal limit drogi skryptu (750 mm). W logu robota 12:35:02 `straznik zatrzymal
naped (zadana -75 / -75)`, czyli zatrzymal go straznik, zanim doszedl stop. Liczona
  jako zatrzymanie; plik zostaje bez zmian.
- Tyl jest slabszy: dalmierz C zlapal karton pozno (proba 8: 497, potem 219 mm; proba 10,
  karton skosem: 639, potem 265 mm), wczesniej pokazywal ok. 0,5-0,7 m niezaleznie
  od drogi. Dotyczy tylko jazdy recznej, `goto` nie cofa.

### N-04, N-05, N-06, zabezpieczenia, `hub-v0.34.0` (26.12.2026, `testy/2026-12-26-n456/`)

N-04 i N-06 na podstawce, kola w powietrzu, jazda w tyl. N-05 na podlodze, `goto`.

- **N-04, przechyl: 3 z 3.** Prog 20 st, najwiekszy kat 24, 29 i 23 st, w logu za kazdym razem
  `straznik zatrzymal naped`. Proba 3 ma w `n456.csv` "KOLA NIE STANELY", bo robot po ok. 1 s
  wrocil ponizej 15 st, wiec straznik zgodnie z zalozeniem puscil naped, a po drugim
  przechyleniu znow go zatrzymal (13:00:52 i 13:00:56 UTC). Powtorzona 13:26 UTC na
  `head-v0.13.0`: 23 st, kola stoja, i to ona liczy sie do wyniku. Skrypt poprawiony: taka probe uznaje teraz za niewazna.
- **N-05, utrata glowicy: 3 z 3.** Zasilanie masztu wylaczane recznie, NIE wyciagany przewod.
  Straznik zglasza brak danych (16) po ok. 0,6 s od wylaczenia, kola stoja w ciagu ok. 0,6 s
  od zgloszenia (telemetria ok. 3 Hz). Pilot konczy z powodem `safety`.
- **N-06, zablokowane kolo: 3 z 3.** Raz enkoder (lewe, moc 80%, 400 ms), dwa razy prad
  (3,38 i 3,22 A ponad progiem 3 A przez 300 ms). Oba silniki odciete, blokada zatrzasnieta.
- Bryla startowala z `power_on` po kazdym N-05 (13:04:42, 13:07:04, 13:08:56, 13:10:44 UTC),
  przyczyna do ustalenia.
- Osie w `head/attitude` byly obrocone o 90 st: plytka IMU ma X w prawo, Y do przodu (przechyl do
  przodu dawal roll -26 st, na lewy bok pitch -29 st). Straznika to nie zmienia (bierze wiekszy
  z katow), pozycji tez nie (staly obrot wchodzi w `b`), ale kompas sloneczny bylby stale
  niezgodny z magnetometrem. Poprawione na wyjsciu glowicy, po wgraniu konieczny `pose_reset`.

### T-01, T-02, T-03, T-05, T-07, lacznosc (26-27.12.2026, `testy/2026-12-26-iot/`)

- **T-01: spelnione**, 5 z 5 odmow, polaczenie kontrolne przyjete (`t01.md`). Proba 2 (bez TLS,
  port 8883) w tym pliku faktycznie szla z TLS, bo `mosquitto_sub` 2.1 sam go wlacza na 8883
  (stad CONNACK 5). Sprawdzone osobno 27.12: na jawny CONNECT broker zrywa polaczenie bez
  odpowiedzi, a port 1883 jest niedostepny. Skrypt poprawiony (`--no-tls`).
- **T-02, T-03, T-05, T-07:** demonstracje, sprawdzone recznie przez autora, bez zrzutow.
  W logu z 24-27.12 komendy zdalne maja potwierdzenie `ESP_OK` (m.in. `mast`, `cams`, `goto`, `ota`).

### T-04, brak lacznosci (27.12.2026, `testy/2026-12-27-t04/`)

- **Brak WiFi: zaliczone, dwa razy.** 11:30-14:08 UTC (2 h 38 min) i 21:36-21:40 (4,7 min), kazdy
  z 7 pomiarow co minute, 0 brakow. Po pierwszej przerwie robot stracil tez zasilanie, a 1117
  rekordow przetrwalo we flashu do wlaczenia o 21:35 i doszlo do bazy (`dropped` 0, `no_time` 0).
- **Restart brokera (ok. 3 min): NIE zaliczone.** Robot polaczyl sie sam, zapisal i wyslal 27
  rekordow, ale w bazie brakuje ok. 2 min. Telegraf nie mial trwalej sesji, a robot polaczyl sie
  przed nim. Poprawka: `persistent_session` w `telegraf.conf` i `max_queued_messages` w brokerze;
  odtworzone lokalnie na Telegrafie 1.32.2: przed 0 z 10, po 10 z 10.
- `completeness.py` bral kazde polaczenie za start (`tele/boot` idzie po kazdym polaczeniu)
  i ukrywal te luke, poprawione (liczy sie zmiana numeru startu).
- **Powtorka na `server-v0.18.0` (22:01:57-22:05:12 UTC): nadal braki.** Z 28 zaleglych rekordow
  do bazy doszlo 20, reszta utknela w brokerze (`max_inflight_messages` domyslnie 20).
  Odtworzone lokalnie co do sztuki: 20 z 28, a z limitem 5000: 28 z 28, 1200 z 1200 i 56 z 56
  po dwoch restartach pod rzad.
- **`server-v0.19.0` (22:22:20-22:25:25 UTC): zaleglosci bez strat**, dotarlo tez 8 rekordow, ktore
  utknely wczesniej. Po ok. 25 s Telegraf przestal jednak zapisywac cokolwiek, az do nastepnego
  wdrozenia (tak samo po obu wczesniejszych restartach). Robot dzialal i po wylaczeniu zasilania
  wrocil sam o 22:32:13 (log brokera), ale jego dane przepadly, bo mial polaczenie i nie buforowal.
- Przyczyna: Telegraf 1.32 po nieudanej probie polaczenia przyjmuje 1000 wiadomosci
  (`max_undelivered_messages`) i staje. Odtworzone lokalnie: rowno 1000 z ok. 3000, tak samo 1.36.
  Poprawka: Telegraf 1.41.0 i `max_reconnect_interval = "5s"`. Proba calego lancucha w Dockerze
  (stop brokera na 30 s): 1200 z 1200 zaleglosci i 2460 z 2500 na zywo.
- **T-04 ZALICZONE na `server-v0.20.0`.** Restart brokera (przerwa od 22:52:48 UTC) i w jej trakcie
  wylaczenie zasilania (ok. 22:56:20-22:57:50): 33 zalegle rekordy przetrwaly zanik zasilania i doszly
  po starcie, 0 brakow w power, soil, water, pose, weather i sun. Zapis na zywo trwa dalej.
- Temperatura baterii nie wrocila po starcie: `brak DS18B20 na GPIO41` (usterka czujnika lub
  przewodu, nie lacznosci). Do naprawy przed P-01.

### T-06 - wadliwa aktualizacja, 28.12.2026: ZALICZONE, 3 z 3

Z `hub-v0.34.0`, celowo zepsute wersje spoza `main`; po kazdej probie bryla sama wrocila do 0.34.0
(`rolled_back` w `tele/boot`). Czas od restartu do nowej wersji do ponownego polaczenia z brokerem:

| Proba | Wersja        | Wada                     | Powrot                   |
| ----- | ------------- | ------------------------ | ------------------------ |
| 1     | `hub-v0.33.1` | awaria 5 s po starcie    | 22 s                     |
| 2     | `hub-v0.33.1` | awaria 5 s po starcie    | 23 s                     |
| 3     | `hub-v0.33.2` | brak polaczenia z siecia | 5 min 14 s (limit 300 s) |

Przy okazji: `tele/ota` w stanie `starting` podawal znieksztalcona wersje (odczyt zwolnionej pamieci),
poprawione w `flora_ota.c`. DS18B20 dziala z przerwami, co wskazuje na luzny styk.

### NF-03, NF-05, NF-06 - masa, serwis, reset, 28.12.2026

- **NF-03 ZALICZONE:** masa z pustym zbiornikiem i pusta doniczka 11,4 kg (limit 15 kg).
- **NF-05 ZALICZONE:** zbiornik i maszt zdejmuja sie bez specjalnych narzedzi (sprawdzone recznie).
- **NF-06 ZALICZONE decyzja wlasciciela (31.12.2026)** po recznym sprawdzeniu: jazda i pompowanie, po 3
  resety, silniki i pompa zostaja wylaczone. Licznik startow bryly tych resetow nie pokazuje: 209
  o 23:29 UTC 27.12, 210 (`power_on`) o 08:42 UTC 28.12.
- **NF-06, predkosc:** kod przycina zadana do 150 mm/s (`hub_drive.c`, `set_speed`); odrzuca wieksza
  tylko `cmd/pid_step`. Zmierzone maksimum przy zadanej 150. W przejazdach testowych 25-26.12 najwyzej 113,5 mm/s (srednia kol).

### F-01 - kierunek slonca, 28.12.2026: proba przy chmurach, NIE do zaliczenia

`sun_compass.py`, seria 1 (10:01-10:10 CET), robot przy oknie, slonce za cienkimi chmurami,
2,6-3,0 klx (prog robota 15 klx). Azymut sciany jeszcze nieznany, wiec to tylko rozrzut miedzy
ustawieniami: najwiekszy 21,1 st, sredni 10,9 st. Obrot robota i pomiar dzialaja; zyroskop po
pelnym obrocie +3,2 st. Blad powtarza sie co 90 st (ciagnie wynik ku przekatnym krzyza).
Do powtorzenia w bezposrednim sloncu.

### F-02 S, F-03, N-02 S - symulacje, 28.12.2026: ZALICZONE po poprawkach

`sh tools/analysis/sim_mc.sh [ziarno]`: prawdziwy kod misji, szukania i pilota, symulowane slonce,
cienie, chmury, przeszkody i blad pozycji 40 mm / 2 st. Zalozenia losowania w naglowku `sim_mc.c`,
ustalone przed pierwszym uruchomieniem. Ziarna 1-5, po 100 scenariuszy.

| Test                               | Przed poprawkami             | Po poprawkach                                         | Wymagane     |
| ---------------------------------- | ---------------------------- | ----------------------------------------------------- | ------------ |
| F-02 S, srodek robota w sloncu     | 85, 84, 90, 85, 84 (428/500) | 94, 94, 93, 95, 89 (**465/500 = 93%**)                | >= 90 na 100 |
| F-03, szukan w dobie zachmurzenia  | do 10                        | **najwyzej 5** (czerwiec), 4 (wrzesien), 3 (grudzien) | <= 5         |
| N-02 S, przyjete cele spoza strefy | 0                            | **0** z 1500                                          | 0            |
| N-02 S, obrys za granica obszaru   | 3-9 na 100, do 57 mm         | **0** z 500, zapas min. 58 mm                         | 0            |

"Przed" dla F-03: ziarna 1-3. Jedno szukanie to do 6 odcinkow, w dobie do 30 odcinkow i ok. 34 m.
Poprawki: dojazd 400 mm po znalezieniu slonca (kopula jest 355 mm przed osia), przerwa zerowana
tylko przy swietle bezposrednim, margines obszaru 400 -> 500 mm. Na robocie jeszcze nie sprawdzone;
N-02 T byl robiony przy 400 mm.
Nieudane F-02 to glownie start w rogu albo cien na wszystkich punktach w zasiegu 1,5 m.

### F-01 - kompas sloneczny w pelnym sloncu, 31.12.2026 (`testy/2026-12-31-f01/`): zmiana celu

- Dwie serie po 8 ustawien przy oknie. Bez azymutu sciany, wiec to rozrzut miedzy ustawieniami.
- **Seria 1:** ustawienie 3 tylko 12 klx (blad 93 st, prawdopodobnie cien). W pozostalych siedmiu
  najwiekszy blad co najmniej ok. 23 st przy dowolnym azymucie sciany.
- **Seria 2:** wszystkie 8 w sloncu (19-40 klx), najwiekszy blad 20,7 st, sredni 11,5 st.
- **Pierwotny cel (kurs do 15 st) NIESPELNIONY.** W pelnym sloncu zwykle tylko jeden czujnik widzi je
  wprost, wiec wynik przeskakuje do najblizszego z czterech kierunkow.
- **Nowy cel, przyjety po tych pomiarach:** strona, z ktorej swieci slonce (do 45 st), i odroznienie
  slonca od cienia kontrastem (max - min) / (max + min). Slonce 0,59-0,78, chmury 28.12 0,35-0,48,
  ustawienie 3 0,31. Prog 0,55.
- Poprawka krzyza z `head-v0.14.0` (dobrana na danych z chmur) w sloncu pogarszala wynik: wycofana.
  Kolumna `meas_az` w obu seriach ja zawiera, wiec raport liczy kat z `lux_*`.
- Zmiany w kodzie: glowna pozycja bez slonca, `contrast_min` 0,25 -> 0,55. Symulacje po zmianie, ziarna
  1-5: F-02 S 465/500, F-03 najwyzej 5 szukan, N-02 S 0 celow spoza strefy i 0/500 wyjazdow.
- **Ocena serii 2: kierunek wzgledny ZALICZONY.** Wskazanie podaza za obrotem robota z odchyleniem
  najwyzej 20,7 st (limit 45) od osi dopasowanej do samych pomiarow.
- **Kierunek bezwzgledny ZALICZONY:** azymut startu 220 st (podany po tescie), najwiekszy blad 28,7 st,
  sredni 14,1 st, limit 45 st. Limit jest zachowany dla startu miedzy 185 a 236 st.
- **Cien (3 pomiary):** kontrast 0,53, 0,58, 0,53 przy 5292, 298 i 566 lx. Sam kontrast (prog 0,55) nie
  wystarcza: 1 z 3 uznany za slonce. Jasnosc rozdziela: w sloncu co najmniej 19 400 lx.
- **Regula po tych pomiarach:** slonce = kontrast >= 0,55 i najjasniejszy czujnik >= 15 000 lx
  (`direct_lux` w `flora_seek.h`, wartosc jak w bramce kompasu). Na tych samych danych: slonce 8 z 8,
  cien 3 z 3. Symulacje (ziarna 1-5) bez zmian. Na robocie jeszcze niesprawdzona.
- Do zrobienia: sprawdzenie progow w ogrodzie i latem.

### P-02 - ZALICZONE, 31.12.2026

- **Temperatura:** 31.12, 14:49-16:38 UTC, 2779 odczytow bez bledu, 20,0-21,1 st, najdluzsza przerwa 15 s.
  Wczesniej czujnik dzialal z przerwami (luzny styk). Potwierdzenie z proby 24 h (P-01): 35768 odczytow bez bledu, 20,5-22,3 st.

Napiecie, prad i tryb energii sa w telemetrii i w panelu (sprawdzone recznie przez wlasciciela).

### E-01 T - pobor pradu, 31.12.2026 (`testy/2026-12-31-e01/`): ZALICZONE

Policzone z nagranej telemetrii INA226, `energy_budget.py`:

| Stan       | Prad                              | Odcinki      | Skad                                                                   |
| ---------- | --------------------------------- | ------------ | ---------------------------------------------------------------------- |
| postoj     | 224 mA                            | 3 x 10 min   | 31.12, 11:45-12:15 UTC, kamery uspione, maszt wlaczony                 |
| jazda      | 664 +- 27 mA, chwilowo do 1269 mA | 26 x 16-85 s | dojazdy F-02 i N-02, 26.12, ok. 60 mm/s po podlodze                    |
| podlewanie | 519 +- 37 mA                      | 4 x 5-10 s   | 23.12, starszy program                                                 |
| uspienie   | < 10 mA                           | 1 odczyt     | 31.12, zasilacz 12,0 V, wyswietlacz 0.00 A; robot spal od 14:33:31 UTC |

- 175 mA z tabeli 4.3 pracy to pomiar przy NIEDZIALAJACEJ kamerze przeszkod: 23.12, 13:30-15:00 UTC,
  srednio 178 mA (`power_postoj_2312.csv`), ale `camera_ok` False przez caly czas. Nie dotyczy sprawnego robota.
- Po naprawie kamery (23.12, 21:50 UTC) postoj wzrosl do ok. 218 mA, jeszcze z usypianym procesorem modulu;
  po wylaczeniu tego usypiania (`2f0166c`) ok. 235 mA (24.12). Samo usypianie daje wiec ok. 15 mA
  (rozne wersje glowicy, orientacyjnie). Przywrocone w kodzie 31.12, jeszcze nie na robocie i nie zmierzone.
- Zuzycie liczone z gorna granica 10 mA we snie: 44,8 Wh/dobe (12,8 V, czasy z tabeli 4.3 pracy) wobec
  ok. 53 Wh uzysku we wrzesniu (praca, PVGIS). Zapas ok. 18%.
- Bezpiecznik mA multimetru przepalony, wiec dokladnej wartosci pradu we snie nie ma.

### E-02 - progi energii, 31.12.2026 (`testy/2026-12-31-e02/`): ZALICZONE

Zasilacz laboratoryjny, uspienie wylaczone na czas proby. Tryb liczony z napiecia filtrowanego (30 s).

| Zmiana napiecia | Godzina (UTC)        | Tryb                     | Napiecie filtrowane | Prog |
| --------------- | -------------------- | ------------------------ | ------------------- | ---- |
| 13,2 -> 12,4 V  | 14:38:57             | normalny -> oszczedny    | 12,60 V             | 12,6 |
| 12,4 -> 11,9 V  | 14:40:39             | oszczedny -> przetrwania | 12,19 V             | 12,2 |
| 11,9 -> 12,6 V  | 14:42:23 -> 14:43:02 | przetrwania -> oszczedny | 12,50 V             | 12,5 |
| 12,6 -> 13,2 V  | 14:45:51             | oszczedny -> normalny    | 12,90 V             | 12,9 |

- Lacznosc i pomiary (prad, napiecie, gleba) bez przerwy dluzszej niz 15 s przez cala probe.
- Wczesniej przy 12,0 V z wlaczonym uspieniem: maszt wylaczony, potem sen 3600 s (13:40-14:33 UTC).
- Odmowy jazdy i podlewania w tych trybach nie sprawdzano na robocie.
- Czujnik temperatury akumulatora (DS18B20) podczas tej proby niewykryty; od 14:49 UTC dziala, patrz P-02.

### R-01 do R-04 - podlewanie, 31.12.2026 (`testy/2026-12-31-podlewanie/`): ZALICZONE

- **R-01, odczyty** (skala: 0% w powietrzu, 100% w wodzie): powietrze 8%, ziemia w miare sucha 35%,
  ziemia przed podlaniem 44-46%, ta sama po 50 ml 63%.
- **Kalibracja pompki:** 50 ml w 11,4 s, czyli 4,4 ml/s.
- **R-02, cykl:** progi na czas proby 50 / 65%, dawka 50 ml, wsiakanie 120 s. Przy 41,5% robot podal
  jedna dawke (15:13:55-15:14:14 UTC, w dwoch porcjach, bo pompka pracuje najwyzej 10 s), odczekal
  2 min i przeszedl w stan `ok`. Pompka wiecej nie ruszyla (do 15:17 UTC).
- (Poprawione w kodzie 31.12, jeszcze nie na robocie: decyzja zapada dopiero po wsiaknieciu.)
- Zaraz po dawce czujnik pokazal chwilowo 98%, a po wsiaknieciu 63%. Ten skok przekroczyl gorny prog
  i zakonczyl podlewanie, choc ustalona wilgotnosc jest 2 punkty ponizej 65%.
- **R-02, limit dobowy:** po obnizeniu limitu ponizej podanych juz 50 ml i wyjeciu czujnika na powietrze
  (ok. 7%) stan `limit` od 15:19:10 do podniesienia limitu przed 15:20:32 UTC. Pompka nie ruszyla.
- **R-04, brak wzrostu:** czujnik w powietrzu (7%), 3 dawki po 20 ml co ok. 35 s (15:20:33, 15:21:07,
  15:21:42 UTC), bez wzrostu, o 15:22:17 awaria `no_rise` i blokada do `cmd/water reset`.
- **R-03:** po spuszczeniu wody telemetria pokazala jej brak (`present` False, 15:23:46 UTC).
- **R-04, pusty zbiornik:** podlewanie wlaczone, wilgotnosc 7% (prog 50%), stan `no_water` od 15:24:05 co
  najmniej do 15:25:39 UTC, pompka nie ruszyla. Recznego `cmd/pump` przy pustym zbiorniku nie ma
  w telemetrii (`refused_dry` 0), wiec ta droga nie jest sprawdzona.

### NF-01 A - zakresy temperatur pracy podzespolow, 31.12.2026 (wymagane 0-40 st)

Z not producenta, chyba ze zaznaczono inaczej.

| Podzespol                           | Zakres [st C]                             | Uwagi                                                                              |
| ----------------------------------- | ----------------------------------------- | ---------------------------------------------------------------------------------- |
| akumulator Qoltec 53701             | rozladowanie -15 do 60, ladowanie 0 do 60 | karta techniczna; wyznacza dolna granice                                           |
| ESP32-S3-WROOM-1 N16R8              | -40 do 65                                 | 65 zamiast 85 przez pamiec PSRAM (octal); najnizsza gorna granica z ukladow logiki |
| kamera OV5640                       | -30 do 70, stabilny obraz 0 do 50         | temperatura zlacza, a modul sam sie grzeje                                         |
| ICM-20948                           | -40 do 85                                 |                                                                                    |
| BME280                              | -40 do 85, pelna dokladnosc 0 do 65       |                                                                                    |
| VEML7700                            | -25 do 85                                 |                                                                                    |
| TCA9548A                            | -40 do 85                                 | wedlug tabeli zamowien                                                             |
| INA226                              | -40 do 125                                |                                                                                    |
| DS18B20                             | -55 do 125                                |                                                                                    |
| CN3722                              | -40 do 85                                 | nota przez wyszukiwarke                                                            |
| XL4015                              | -40 do 125                                | temperatura zlacza                                                                 |
| MP1584EN                            | -20 do 85                                 | nota przez wyszukiwarke                                                            |
| XKC-Y25                             | 0 do 105                                  | nota wersji 12 V (SEN0204)                                                         |
| JSN-SR04T                           | -10 do 70                                 | opisy sprzedawcow, nie nota                                                        |
| czujnik gleby v1.2                  | -10 do 60                                 | opis sprzedawcy, inne zrodla podaja szerzej                                        |
| pompa perystaltyczna                | 0 do 40 (Kamoer NKP)                      | model pompy w robocie do potwierdzenia; bez zapasu u gory                          |
| silniki JGB37-520                   | brak noty                                 | sprzeczne opisy sprzedawcow                                                        |
| sterownik MDD10A                    | nie podano                                | instrukcja: tylko proby w 25 st                                                    |
| panel PV 20 W, modul D4184, IRF4905 | nie sprawdzono                            |                                                                                    |

Zakresy dotycza otoczenia podzespolu. W obudowie na sloncu jest cieplej niz na zewnatrz, a tego nie mierzono.

### NF-04 A - materialy elementow zewnetrznych, 31.12.2026 (z tresci pracy)

| Element                                         | Material           | Drukowany | Odpornosc na UV                     |
| ----------------------------------------------- | ------------------ | --------- | ----------------------------------- |
| korpus, pokrywa gorna, pokrywa zbiornika, rygle | ASA                | tak       | tak                                 |
| glowica masztu z pokrywa i daszkiem             | ASA                | tak       | tak                                 |
| kolnierz wokol masztu, uszczelki glowicy        | TPU 95A            | tak       | nie ASA; element wymienny           |
| zlaczki nawadniania                             | PETG               | tak       | nie ASA; polozenie do potwierdzenia |
| oslona czujnika powietrza (klatka)              | nie podano w pracy | ?         | do potwierdzenia                    |
| kopula kompasu                                  | akryl              | nie       | tak                                 |
| maszt                                           | kompozyt weglowy   | nie       | zywica wymaga lakieru               |
| uszczelka pokrywy                               | EPDM               | nie       | tak                                 |

Platforma testowa i pierwsza glowica (PLA, PETG) nie sa czescia robota docelowego.

### P-01, NF-01 T - 24 h ciaglej pracy, 31.12.2026 15:30 - 1.01.2027 15:30 UTC (`testy/2026-12-31-p01/`): ZALICZONE

- `hub-v0.35.0`, `head-v0.14.0`; sen, podlewanie, pilot i straznik wylaczone, robot na akumulatorze.
- **Kompletnosc** (`completeness.py`, pomiar co 60 s): 0 brakow w 7 tematach (napiecie i prad, gleba, temperatura,
  woda, pozycja, pogoda, slonce); najdluzsza przerwa 50 s.
- **Restarty: brak.** Czas pracy bryly i glowicy na koncu 88845 s, licznik startow bryly caly czas 221. Powtorzone
  wpisy `boot` to ponowne polaczenia z brokerem.
- **Temperatura akumulatora (DS18B20):** 35768 odczytow bez bledu, 20,5-22,3 st.
- **Zasilanie:** 13,22 -> 13,06 V, srednio 224 mA; do 13:50 UTC ok. 226 mA, potem ok. 190 mA.
- NF-01 T: proba w temperaturze pokojowej, granic 0 i 40 st nie sprawdza.
