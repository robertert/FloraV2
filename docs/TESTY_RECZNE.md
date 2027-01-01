# Kalibracje i sprawdzenie robota

Kolejność ma znaczenie, każdy krok zakłada, że poprzednie się udały. Komendy
wysyła się z panelu albo przez MQTT (prefiks `flora/<numer>/`). Wyniki zapisują
się w pamięci robota od razu, bez wgrywania programu. Wyniki testów są
w [`DZIENNIK_TESTOW.md`](DZIENNIK_TESTOW.md).

**Przed startem:** wgrany program na wszystkich trzech jednostkach
([`PRZEWODNIK.md`](PRZEWODNIK.md)), pełny zbiornik i roślina w doniczce.
Pierwsze uruchomienie napędu zawsze z kołami w powietrzu.

Kamery śpią, gdy robot stoi. Na czas pracy z nimi: `cmd/cams 1800`, na koniec
`cmd/cams auto`.

## 1. Głowica: kurs

| Krok | Komenda | Dobry wynik |
|---|---|---|
| offset żyroskopu, robot nieruchomo | `cmd/head_gyro_cal` | ułamek st/s |
| poziom płytki (robot sam się obraca) | `cmd/level_cal auto` | kilka stopni na `head/level_cal` |
| magnetometr, z dala od stali | `cmd/mag_cal auto` | status 0, sektory >= 10/12, osie < 1,6, rozrzut < 5% |

Sprawdzenie:

- obrót robota o 90 st **w prawo** zwiększa `heading` o ok. 90; jeśli maleje,
  nie jechać dalej,
- klocek ok. 10 st pod kołem zmienia kurs o najwyżej 2 st,
- stalowy przedmiot obok głowicy włącza `mag_disturbed`, a kurs zostaje.

## 2. Koła i rozstaw

Kolejność: koła, rozstaw, jeszcze raz koła (te wartości zależą od siebie).
Na docelowym podłożu, bo na trawie poślizg jest inny.

1. Zaznaczyć start, `cmd/wheel_cal go` (3 m prosto; w pokoju `go 1500`).
2. Zmierzyć taśmą drogę w linii prostej i podać ją: `cmd/wheel_cal <mm>`.
   `wheel_ratio` ma wyjść w granicach 0,97-1,03. Powtórzyć 2-3 razy.
3. `cmd/track_cal` (3 obroty w lewo, 3 w prawo). Wynik `ok`, strony różnią się
   o mniej niż 5%.
4. Powtórzyć kroki 1-2.

Ręczna poprawka: `cmd/config/track_mm`, `wheel_mm`, `wheel_ratio`; `-` wraca do
wartości domyślnej.

## 3. Regulator prędkości

`cmd/config/drive_mode pid`, wykres na `tele/pid`. Najpierw koła w powietrzu,
potem na ziemi.

1. `pid_ks`: najmniejsza moc, przy której koło rusza.
2. `pid_kff`: `cmd/pid_step "150 3000"`, samo sprzężenie w przód ma dać
   prawie zadaną prędkość.
3. `pid_kp` do lekkiego przeregulowania, potem `pid_ki` usuwa resztę uchybu.

Nastawy domyślne są z podłogi (24.12.2026), na trawie trzeba je sprawdzić.

## 4. Kamery i paliki

- **Ogniskowa** (`FLORA_HEAD_TAG_FOCAL_PX`, dziś 320): znacznik 300 mm na wprost
  w odległości 2000 mm, `nowa = 320 * odległość zmierzona / odległość z logu`.
- **Obrót kamery:** znacznik na osi robota, kąt z logu głowicy ze zmienionym
  znakiem do `cmd/config/cam_yaw_deg`.
- **Położenie kamery i wysokości:** taśmą, `cam_x_mm`, `cam_y_mm`, `cam_h_mm`,
  `tag_h_mm` (środek znacznika).
- **Kamera przeszkód:** wysokość obiektywu nad ziemią w `camcmd/config/cam_h_mm`
  (wcześniej `headcmd/cam_wifi 600`). Bez niej wszystkie sektory są "nie wiem"
  i robot nie pojedzie do przodu.
- **Paliki:** każdy `cmd/tag "<id> <x_mm> <y_mm>"`. Na postoju przed palikiem
  `n_tag` ma rosnąć, a `spos_mm` spadać.

## 5. Miejsce, pompa, gleba, prąd

- **Miejsce pracy:** `cmd/config/site_lat`, `site_lon`, `mag_decl`
  (deklinacja z kalkulatora NOAA).
- **Pompa:** `cmd/pump 10000` do menzurki, potem `cmd/pump_cal <ml>`.
- **Gleba:** odczyt w suchej i świeżo podlanej ziemi, z tego `w_dry` i `w_wet`.
- **INA226:** stały prąd >= 0,3 A z multimetrem, `cmd/ina_cal <A>`, restart.

## 6. Włączanie funkcji autonomicznych

Domyślnie są wyłączone. Włączać po kolei, następną dopiero po sprawdzeniu
poprzedniej (`cmd/config/<klucz> 1`).

1. **`guard_en`, strażnik.** Dłoń przed przednim czujnikiem zatrzymuje jazdę
   w przód, a cofanie działa. Przechył ponad 20 st zatrzymuje wszystko.
   Wyłączenie masztu (`cmd/mast off`) zatrzymuje jazdę do punktu. Na końcu dojazd
   do kartonu.
2. **Dead-man.** Zamknięcie panelu albo wyłączenie WiFi w trakcie jazdy
   zatrzymuje robota po 1,5 s.
3. **`pilot_en`, jazda do punktu.** `cmd/pose_reset`, `cmd/goto "1000 0"`. Cel
   poza obszarem ma być odrzucony, a karton na trasie objechany.
4. **`water_en`, podlewanie.** Na próbę `w_soak_s 60`. Czujnik w powietrzu: po
   3 dawkach awaria `no_rise`. Pusty zbiornik: `no_water`.
5. **`mission_en`, szukanie słońca.** Najpierw zapisać `lux` i `contrast`
   w słońcu i w cieniu, potem `cmd/mission seek` na pustym placu.
6. **`sleep_en`, sen.** Na próbę `e_day_s 60`. Robot znika na minutę i wraca
   z zachowaną pozycją.
