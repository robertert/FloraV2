# Plan testów do rozdziału 6

Cel: zebrać dane do każdego kryterium z tabeli 3.5 pracy i ułożyć z nich
rozdział 6 (sekcje 6.1-6.12). Procedury krok po kroku są w
[`TESTY_RECZNE.md`](TESTY_RECZNE.md), historia wyników w
[`DZIENNIK_TESTOW.md`](DZIENNIK_TESTOW.md). Ten plik mówi, **co** mierzymy,
**ile razy**, **skąd biorą się dane** i **co trafia do pracy**.

Założenia (14.12.2026): obudowa docelowa w końcowym montażu, 1-2 tygodnie
na testy, trawa tylko przy dobrej pogodzie i krótko. Robot docelowy
zaczyna od zera: każda kalibracja z platformy testowej jest do powtórzenia
(masa, geometria kół, położenie głowicy i śruby obok magnetometru są inne).

---

## 0. Uruchomienie robota docelowego (przed testami z rozdziału 6)

Każdy etap zakłada, że poprzednie przeszły. Wyniki kalibracji idą do NVS
bez flashowania; po każdym etapie zrzut ustawień `dump_config.py` do
`testy/<data>-uruchomienie/`, żeby było wiadomo, z jakimi nastawami
robiono testy. Szczegóły komend: TESTY_RECZNE.md, numery sekcji w nawiasie.

### A. Przed pierwszym zasileniem (bez akumulatora)

- [ ] Multimetr: brak zwarcia szyny +12 V i obu +5 V do masy, biegunowość
      XT60, bezpiecznik główny 7,5 A i bezpiecznik ładowania na miejscu.
- [ ] Złącze masztu: ciągłość 5 V, GND, TX/RX skrzyżowane, ekran.
- [ ] Przewody silników i enkoderów: lewe na lewym kanale MDD10A (22.11
      luźny DIR lewego koła dał jazdę tylko do przodu), żadnego przewodu
      przy kołach i wałach.
- [ ] Koła w powietrzu (podstawka pod korpus) na czas etapów B-E.

### B. Pierwsze zasilenie z zasilacza laboratoryjnego

- [ ] 12,8 V, ograniczenie prądu 0,5 A. Pobór samej bryły (maszt i
      sterownik silników wyłączone kluczami): zapisać, oczekiwane
      kilkadziesiąt mA. Wyższy = szukać przyczyny przed dalszym krokiem.
- [ ] Napięcia: 5 V za MP1584, 3,3 V na ESP bryły.
- [ ] `cmd/mast on`: 5 V za XL4015 na głowicy, pobór z masztem.
- [ ] Ograniczenie podnieść do 3 A dopiero przed etapem E.

### C. Firmware i łącza

- [ ] `sh tools/host_tests.sh` -> `WSZYSTKO OK`.
- [ ] Wgrać KABLEM bryłę, głowicę i moduł kamery przeszkód (bufor
      telemetrii wymaga partycji `spool`). Zapisać commit.
- [ ] `tele/boot` z bryły i głowicy, przyczyna resetu `poweron`.
- [ ] Łącze w maszcie: liczniki ramek w telemetrii, `err_crc` 0 na postoju,
      `ATTITUDE` z flagą synchronizacji czasu po 10 s, ramki przeszkód
      przekazywane przez głowicę.
- [ ] Ustawienia domyślne: `config_auto` wszystkie `*_en` = 0.

### D. Czujniki (koła w powietrzu)

- [ ] INA226: prąd z multimetrem szeregowo przy stałym obciążeniu >= 0,3 A,
      `cmd/ina_cal <A>`, restart (7).
- [ ] DS18B20 (`tele/temp`), BME280 (`head/weather`) - wartości sensowne.
- [ ] Gleba: surowy odczyt w powietrzu i w wodzie (7), poziom wody:
      zbiornik pełny / pusty.
- [ ] Dalmierze: dłoń przed każdym, który to A, B, C (8, strażnik).
- [ ] IMU: `head/attitude` przechył i pochylenie ok. 0 na poziomej
      podłodze, kurs reaguje na obrót ręką całego robota.
- [ ] Krzyż VEML: zasłanianie po jednym kanale, N/E/S/W na swoich
      miejscach (5).
- [ ] Kamery: `cmd/cams 600`, potem klatka z głowicy (znacznik z ręki
      wykrywany) i z modułu przeszkód (`head/obstacles` 4 Hz,
      `head/cam` `active: true`). `cmd/cams auto`: po ok. 15-25 s obie
      śpią (`active: false`, log "kamera uspiona").

### E. Elementy wykonawcze (koła w powietrzu, zasilacz 3 A)

- [ ] `drive_mode pwm`, mała moc: każde koło osobno, kierunek do przodu,
      enkoder liczy w górę (`tele/drive`). Zły znak = `invert` / zamiana
      kanałów enkodera, NIE jechać dalej.
- [ ] Klucz sterownika silników (`mdd_key_en 1`): pierwsza komenda rusza
      po ok. 0,1 s, 10 s po zatrzymaniu pobór spada.
- [ ] Strażnik utyku: koło przytrzymane ręką -> zatrzask, `stall_clear`.
- [ ] Pompa: `cmd/pump 2000` z wężykiem w zbiorniku, woda płynie.
- [ ] Deadman: zamknięcie panelu w trakcie jazdy -> stop po 1,5 s.

### F. Akumulator i robot na ziemi

- [ ] Akumulator zamiast zasilacza, `tele/power` zgodne z multimetrem.
- [ ] Pełny zbiornik, roślina w doniczce (masa docelowa) - od tej chwili
      wszystkie kalibracje napędu w tej konfiguracji.

### G. Kalibracje (kolejność wynika z zależności)

Kamery śpią na postoju: przed G10-G13 i G18 `cmd/cams 1800`.

| # | Kalibracja | Zależy od | Komenda / sekcja | Zapisać |
|---|---|---|---|---|
| 1 | offset żyroskopu | bezruch | `cmd/head_gyro_cal` (1) | offset |
| 2 | wstępny PID: `pid_ks`, `pid_kff` | napęd (E) | (3), koła w powietrzu, potem na podłodze | ks, kff |
| 3 | poziom płytki głowicy | jazda (obrót 180°) | `cmd/level_cal auto` (1) | przekrzywienie |
| 4 | magnetometr | poziom, z dala od stali | `cmd/mag_cal auto 40` (1) | hard iron, osie, rozrzut, pole, inklinacja |
| 5 | kierunek i jakość kursu | 4 | obrót w prawo = kurs rośnie; klocek 10°; telefon N/E/S/W (1) | odchyłki |
| 6 | koła (średnica, różnica) | kurs (5), PID (2) | `cmd/wheel_cal go 1500` (w pokoju 3 m się nie zmieści) + taśma, 3x (3) | średnica, `wheel_ratio` |
| 7 | rozstaw | 6 | `cmd/track_cal 3` (3) | L / P, wynik |
| 8 | koła drugi raz | 7 | jak 6, 2x | czy zbieżne |
| 9 | PID końcowy: `kp`, `ki`, `acc`, `vmax` | 8 | `cmd/pid_step "150 3000"` (3) | nastawy, wykres |
| 10 | geometria kamery głowicy | montaż | taśma: `cam_x_mm`, `cam_y_mm`, `cam_h_mm`; `tag_h_mm` palików (4) | wartości |
| 11 | ogniskowa | znacznik 300 mm | 2000 mm na wprost (4) | f [px] |
| 12 | obrót kamery `cam_yaw_deg` | 10, 11 | znacznik na osi robota (4) | kąt |
| 13 | wysokość kamery przeszkód | montaż | `FLORA_CAM_HEIGHT_MM` + flash modułu (6) | mm |
| 14 | miejsce pracy | - | `site_lat`, `site_lon`, `mag_decl` (5) | wartości |
| 15 | pompa | - | `cmd/pump 10000` do menzurki, `cmd/pump_cal <ml>` (7) | ml/s |
| 16 | gleba i progi | docelowa ziemia | odczyt sucha / świeżo podlana, `w_dry`, `w_wet` (8) | progi |
| 17 | próg strażnika z przodu | PID (9) | dojazd do kartonu, droga hamowania, `g_front_mm` (8) | próg |
| 18 | mapa palików | miejsce testu | `cmd/tag "<id> <x> <y>"` (4) | mapa |

Wyniki etapów A-G to sekcja 6.2 pracy (podzespoły i kalibracje) oraz
brakujące liczby w rozdziale 4 (rozstaw kół, masa).

---

## 1. Zasady

- **Zakres:** testujemy tylko kryteria z tabeli 3.5 pracy, nic ponad
  (mało miejsca w pracy).
  Kalibracje z sekcji 0 nie są testami, ale bez nich robot nie pojedzie;
  ich wyniki i tak wypełniają 6.2 i brakujące liczby w rozdziale 4.
- **Sesja = katalog** `testy/<data>-<nazwa>/`: `README.md` (stanowisko,
  commit firmware, co zmieniono), `marks.csv` z `mark.py`, `truth.csv`
  (pomiary taśmą), zrzut `dump_config.py`, CSV z `export_run.py`.
- **Miejsce: pokój ok. 2,5 x 2 m.** Wszystko poza F-04 (trawa) i NF-02
  (woda) robimy w pokoju. Układ:
  - robot ma ok. 0,66 x 0,4 m i obraca się w miejscu w kole o promieniu
    ok. 0,35 m, więc od ścian trzymamy 0,5 m,
  - **trasa:** prostokąt 1,5 x 1 m na środku pokoju (obwód 5 m), rogi
    i środki boków oznaczone taśmą - punkty do `truth.csv`,
  - **obszar roboczy** (`cmd/area`) = ten prostokąt powiększony o 0,4 m,
    czyli ok. 2,3 x 1,8 m - granica jest na podłodze, a nie na ścianach,
  - **palik ze znacznikiem 300 mm** w jednym rogu pokoju (2-2,5 m od trasy),
    drugi w przeciwległym, jeśli się zmieści,
  - **magnetometr:** przed `mag_cal` odsunąć stalowe rzeczy (kaloryfer,
    rama łóżka, głośniki) na ile się da; wynik i tak będzie gorszy niż
    na trawniku - zapisać `rozrzut` i `ref_h_ut` uczciwie.

---

## 2. Testy: jedno kryterium = jeden test

Metody jak w tabeli 3.5: T test na robocie, S symulacja / komputer,
A analiza, D demonstracja. Kryteria z `?` mają wartości (pogrubione)
zatwierdzone 14.12.2026 do wpisania w tabelę 3.5; mogą jeszcze drgnąć.

### Ruch i nasłonecznienie

| ID | Test | Ile | Miejsce | Dane / skrypt |
|---|---|---|---|---|
| F-01 | strona słońca i cień: 8 orientacji co 45° w słońcu, po 1 min, kierunek z krzyża podąża za obrotem robota (żyroskop, NOAA), odchylenie <= 45° od osi dopasowanej, azymut bezwzględny niesprawdzany; słońce = kontrast >= 0,55 i najjaśniejszy czujnik >= 15 klx, inaczej cień | 1 seria + 3 pomiary w cieniu | w pokoju przy oknie, w plamie słońca (okno na południe) albo balkon | `tele/nav_sun`, `sun_compass.py` |
| F-02 S | symulacja: losowy ogród, cień i start | **100 scenariuszy, >= 90 w słońcu** | komputer | `sim_mc` |
| F-02 T | `goto` do celów w prostokącie trasy (rogi, środki boków, środek) | 20 | pokój | `tele/pilot`, `goto_stats.py` |
| F-03 | symulacja doby pełnego zachmurzenia | 1 doba, **<= 5 szukań** (jedno szukanie to kilka odcinków) | komputer | `sim_mc` |
| F-04 | przejazd po trawie z obrotami w miejscu, film | **5 m**, 1x | trawnik (jedyny test poza domem) | film + `tele/drive` |

F-01 w grudniu: słońce max ok. 17° nad horyzontem, okno ok. 10:30-13:30
w bezchmurny dzień. Przez szybę natężenie spada o ok. 20%, a próg to
15 klx - w bezpośrednim słońcu wystarczy. Kopuła musi być w plamie
słońca, nie w cieniu ramy okna. Bez słonecznego dnia: zapis w 7.3.
F-04: jeśli nie będzie pogody na trawnik, wymaganie "częściowo" (jazda
tylko po podłodze) z uzasadnieniem w 7.3.

### Lokalizacja i bezpieczeństwo jazdy

| ID | Test | Ile | Miejsce | Dane / skrypt |
|---|---|---|---|---|
| N-01 | prostokąt 1,5 x 1 m: 1 okrążenie = 5 m, postój w 6 punktach; potem 3 okrążenia (15 m) - błąd nie rośnie z drogą; palik ze znacznikiem w rogu pokoju | 3 przejazdy po 5 m + 1 po 15 m | pokój | `tele/pose*`, `mark.py` + taśma, `pose_errors.py` |
| N-02 S | symulacja: losowe obszary i cele, także przy granicy | **100 scenariuszy, 0 celów poza obszarem** | komputer | `sim_mc` |
| N-02 T | obszar `cmd/area` jak w układzie pokoju; cele 300 mm od granicy (odmowa), 500 mm (jedzie), poza obszarem | 10 | pokój | `tele/pilot`, log |
| N-03 S | czułość na oznaczonych zdjęciach | zbiór z `tools/vision/data` | komputer | `vision_eval.py` |
| N-03 T | karton na drodze `goto` wzdłuż dłuższego boku pokoju (ok. 1,5 m rozbiegu), z przodu i z tyłu | 10 | pokój | `tele/safety`, film |
| N-04 | przechylenie robota ręcznie ponad 20° w trakcie jazdy | 3 | biurko / podłoga | `tele/safety` |
| N-05 | wyłączenie zasilania masztu w trakcie jazdy (`cmd/mast off`) | 3 | podłoga | `tele/safety`, `tele/drive` |
| N-06 | zablokowanie koła ręką w trakcie jazdy | 3 | koła w powietrzu | `tele/drive` (stall) |

### Opieka nad rośliną (stanowisko na biurku: doniczka, zbiornik, menzurka)

| ID | Test | Ile | Dane |
|---|---|---|---|
| R-01 | odczyt w ziemi suchej i świeżo podlanej vs kalibracja | 1 seria | `tele/soil` |
| R-02 | cykl podlewania od suchej ziemi do progu; limit dobowy skrócony na próbę | 1 cykl + limit | `tele/water`, `tele/pump` |
| R-03 | spuszczenie wody poniżej czujnika poziomu | 1 | `tele/water` |
| R-04 | pusty zbiornik; czujnik wyjęty z ziemi (3 dawki bez wzrostu) | 1 + 1 | `tele/water` |

R-02 S i R-04 S: testy hostowe `flora_water` (już są).

### Monitorowanie warunków

| ID | Test | Dane / skrypt |
|---|---|---|
| P-01 | praca ciągła **24 h** w jednym miejscu, także w nocy | `completeness.py` |
| P-02 | zrzut panelu z napięciem, prądem i trybem energii | demonstracja |

### Łączność i zdalna obsługa (biurko)

| ID | Test | Ile | Dane / skrypt |
|---|---|---|---|
| T-01 | `FLORA_MQTT_PASS=... tools/analysis/broker_check.sh <domena> testy/<data>-iot`: 6 prób (bez TLS x2, bez loginu, złe hasło, obcy login, kontrola) | 1 seria | `broker_check.sh` -> `t01.md` |
| T-02 | zrzuty panelu i Grafany | - | demonstracja |
| T-03 | komendy z panelu z potwierdzeniem | 5 | `ack/*` w logu |
| T-04 | WiFi off 10 min, restart brokera, zanik zasilania | po 1 | `completeness.py` |
| T-05 | zmiana parametru z panelu, restart, wartość zostaje | 1 | demonstracja |
| T-06 | OTA z celowo wadliwą wersją | 3 | `tele/ota`, `tele/boot` |
| T-07 | jazda ręczna z panelu, film | 1 | demonstracja |
| T-08 | przejazd z N-01 nagrany i odtworzony `replay` | 1 | `replay` (jest) |

### Gospodarka energią

| ID | Test | Dane / skrypt |
|---|---|---|
| E-01 T | pobór w trybach: postój, jazda, pompa (INA226), uśpienie (multimetr szeregowo): postój 3 x 10 min, jazda 5 x 1-2 min, pompa 5 x 10 s | `tele/power`, `energy_budget.py` |
| E-01 A | Wh/dobę z profilu dnia vs uzysk panelu z PVGIS, miesiące IV-IX | `energy_budget.py` |
| E-02 | zasilacz laboratoryjny: 12,8 -> 12,4 -> 12,0 V i z powrotem; pomiary i łączność trwają | `tele/energy` |

### Niefunkcjonalne

| ID | Test | Miejsce |
|---|---|---|
| NF-01 A | tabela zakresów temperatur pracy podzespołów z not katalogowych | - |
| NF-01 T | ta sama praca ciągła co P-01 (**24 h**), brak restartów z błędem (`tele/boot`) | - |
| NF-02 | polewanie wodą 5 min z każdej strony przy włączonej elektronice, potem oględziny wnętrza. **Ostatni test.** | brodzik / wanna albo na zewnątrz |
| NF-03 | ważenie z rośliną i pełnym zbiornikiem | waga |
| NF-04 A | zestawienie materiałów elementów zewnętrznych (tab. 4.1) | - |
| NF-05 | wyjęcie zbiornika i zdjęcie masztu, zdjęcia, czas | biurko |
| NF-06 | max prędkość z `tele/drive` ze wszystkich testów; reset w trakcie jazdy i w trakcie dawki, 3x | podłoga |
| NF-07 | `sh tools/host_tests.sh` -> `WSZYSTKO OK` (jest) | komputer |

### Rozdział 6 a te testy

- 6.2 kalibracje: wyniki sekcji 0, bez osobnych testów.
- 6.3 regulacja prędkości: tabela 3.5 ma tu tylko NF-06; wykres
  odpowiedzi skokowej jest już z 22.11 (`testy/2026-11-22-plansza/4-strojenie-pid`).
  Nowego testu nie trzeba; kalibracja G9 i tak da świeży wykres.
- 6.4 N-01, T-08. 6.5 F-01. 6.6 N-03 S. 6.7 F-02 T, N-02 T, N-03 T.
  6.8 N-04-N-06, R-01-R-04, F-02 S, F-03, N-02 S. 6.9 T-01-T-08, P-01, P-02.
  6.10 E-01, E-02. 6.11 F-04, NF-01, NF-02. 6.12 macierz.

---

## 3. Skrypty

W `tools/analysis/`. Bez pip poza matplotlib.

| Skrypt | Wymagania | Stan |
|---|---|---|
| `mark.py` | wszystkie z taśmą | jest |
| `dump_config.py` | wszystkie sesje | jest |
| `pose_errors.py` | N-01 | do napisania po pierwszych danych |
| `n01_run.py`, `f02_run.py`, `n02_run.py`, `n03_run.py`, `n456_run.py` | N-01, F-02 T, N-02 T, N-03 T, N-04-N-06: prowadzą przejazd, liczą wynik | są |
| `broker_check.sh` | T-01 | jest (sprawdzony na lokalnym brokerze TLS: poprawny -> spełnione, z anonimowymi -> niespełnione) |
| `completeness.py` | P-01, T-04 | jest (sprawdzony na danych z 25 i 26.12) |
| `energy_budget.py` | E-01 T (pobór i Wh/dobę; uzysk panelu osobno) | jest (sprawdzony na danych sztucznych) |
| `sun_compass.py` | F-01 | gotowy |
| `vision_eval.py` | N-03 S | do napisania (potrzebne etykiety zdjęć) |
| `sim_mc.sh` (C) | F-02 S, F-03, N-02 S | jest |

---

## 4. Harmonogram

| Dzień | Co | Wymagania |
|---|---|---|
| 1 | uruchomienie A-F | - |
| 2 | kalibracje G, ważenie, serwis, reset w jeździe | NF-03, NF-05, NF-06 |
| 3 | pokój: N-01 z nagraniem, 20 dojazdów, obszar, karton | N-01, T-08, F-02 T, N-02 T, N-03 T |
| 4 | zabezpieczenia napędu; podlewanie na biurku | N-04-N-06, R-01-R-04 |
| 5 | IoT, OTA, bufor; pobór w trybach; zasilacz lab. | T-01-T-07, E-01 T, E-02 |
| 6-8 | praca ciągła 24 h w tle; symulacje, zdjęcia, bilans energii | P-01, NF-01, F-02 S, F-03, N-02 S, N-03 S, E-01 A |
| słoneczny dzień | F-01, F-04 | F-01, F-04 |
| ostatni | szczelność, macierz weryfikacji | NF-02 |

---

## 5. Otwarte sprawy

- Wartości w miejsce `?` w tabeli 3.5 zatwierdzone 14.12.2026 (pogrubione
  wyżej): F-02 90/100, F-03 <= 5 szukań, N-02 100 scenariuszy,
  F-04 5 m, P-01 i NF-01 24 h. Wpisać do pracy.
- Ogniskowa kamery: praca mówi, że doprecyzowana pomiarem - zrobić w G11.
- Rozstaw kół do 4.1.2 z kalibracji G7.
