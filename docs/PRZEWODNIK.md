# Doniczka-robot - przewodnik pracy z projektem

Praktyczny opis po polsku: budowanie, debug przez MQTT, OTA, podglad kamery,
narzedzia, testy. Przeglad projektu po angielsku jest w [`README.md`](../README.md),
pelna architektura w [`ARCHITEKTURA.md`](ARCHITEKTURA.md), spis dokumentow w [`README.md`](README.md).

Autonomiczna, solarna, mobilna doniczka: jezdzi po trawniku za sloncem, mierzy
warunki i sama podlewa rosline. Praca inzynierska AGH, termin styczen 2027.

Cos nie dziala przy uruchamianiu? Zacznij od [`CZESTE_BLEDY.md`](CZESTE_BLEDY.md).

## Uklad repozytorium

Trzy jednostki ESP32-S3 w jednym repo: `hub/` (bryla, jednostka DOLNA),
`node/` (glowica masztu), `tagcam/` (kamera przeszkod w maszcie), wspolne
komponenty w `components/` (dolaczane przez `EXTRA_COMPONENT_DIRS`).
Nazwy `hub` i `node` pochodza z wczesniejszej wersji projektu. Pelny uklad
katalogow: `README.md`, szczegoly: `docs/ARCHITEKTURA.md`, rozdzial 4.

## Wymagania

ESP-IDF **v6.1**, zainstalowane przez EIM w `~/.espressif/v6.1/esp-idf`.
Obie jednostki to ESP32-S3.

## Praca z projektem

`./dev.sh` sam wciaga srodowisko ESP-IDF i wykrywa port, wiec nie trzeba
niczego sourcowac:

```sh
./dev.sh hub build      # zbuduj bryle
./dev.sh hub fm         # build + flash + monitor, najczestszy cykl
./dev.sh hub monitor    # sama konsola, wyjscie Ctrl+]
./dev.sh hub menuconfig
./dev.sh ports          # co widac na USB
./dev.sh help           # pelna lista komend
```

Nieznane komendy leca wprost do `idf.py`, np. `./dev.sh hub partition-table`.

Przy dwoch podlaczonych plytkach trzeba wskazac port:
`FLORA_PORT=/dev/cu.usbmodem101 ./dev.sh hub fm`.

## Debug przez MQTT

Bryla publikuje wszystko, co do niej dociera (wlasne czujniki i wiadomosci
glowicy), pod `flora/robot1/tele/*` i `flora/robot1/head/*`, a komendy
przyjmuje z `flora/robot1/cmd/*` (opis w `hub/main/hub_remote.h`).

1. Broker na Macu (`brew install mosquitto`):
   `mosquitto -c tools/dashboard/mosquitto.conf -v`
2. Adres brokera dla robota to IP Maca w tej samej sieci: klucz `mqtt_uri`
   w NVS (`cmd/config/mqtt_uri`).
3. Panel: `cd ui && npm install && npm run dev`, w przegladarce
   `http://localhost:5173`, adres brokera `ws://<ip-maca>:9001`. Strzalki na
   klawiaturze jada, spacja to STOP. Bez robota: symulator, opis w `ui/README.md`.
   Na serwerze panel jest pod `https://<domena>/panel/`.
4. Z terminala: `mosquitto_sub -t 'flora/robot1/#' -v`,
   `mosquitto_pub -t flora/robot1/cmd/pump -m on`.

Naped z panelu staje sam po 1,5 s bez odswiezenia komendy (dead-man),
wiec zerwane WiFi nie zostawi jadacego robota.

**Do jakiego brokera laczy sie robot** - po kolei, az ktorys odpowie:

1. WiFi i adres z NVS (zmieniane zdalnie, patrz nizej),
2. to samo WiFi, serwer z firmware (`FLORA_MQTT_URI_DEFAULT` w `flora_board.h`),
3. poprzednia siec WiFi, ktora dzialala (po zmianie na zle dane).

WiFi nie ma w kodzie. Robot, ktory go nie zna (nowy, po resecie albo
`erase-flash`), czeka na Bluetooth: apka albo `tools/ble/flora_ble.py`.

Robot bez partycji `fctry` (`robot1`) trzyma w NVS takze haslo brokera i kod
parowania, wiec po `erase-flash` nie wroci ani przez WiFi, ani przez Bluetooth.
Wtedy wgraj mu `fctry.bin` (`tools/factory/new_robot.py`).
Broker na Macu jako zapas: `idf.py menuconfig` > "Flora: siec", tylko do prac.

**Ustawienia zdalnie** (karta "Ustawienia" w panelu albo z terminala), zapis
do NVS, siec i broker dzialaja po restarcie:

```sh
mosquitto_pub -t flora/robot1/cmd/config/mqtt_uri -m mqtt://172.20.10.14:1883
mosquitto_pub -t flora/robot1/cmd/reboot -m 1
```

Klucze: `wifi_ssid`, `wifi_pass`, `mqtt_uri`, `mqtt_user`, `mqtt_pass`,
`soil_dry`, `soil_wet`; wartosc `-` kasuje ustawienie. Zly adres albo haslo
w NVS nie wymaga podlaczania kabla - robot przejdzie do kolejnych prob.

**Diagnostyka zdalna** (`hub/main/hub_diag.c`):

- `tele/log` - ostrzezenia i bledy z logu ESP (poziomy W i E). Kolejka
  trzyma je takze bez polaczenia, wiec bledy z uruchamiania i z przerwy w
  sieci wychodza po polaczeniu. Konsola USB dostaje wszystko jak dotad.
- `tele/boot` (retain) - wersja firmware, data budowania, powod ostatniego
  restartu (`panic`, `task_wdt`, `brownout`... = awaria) i licznik startow.

Wersja firmware pochodzi z tagu `hub-vX.Y.Z` (`git tag hub-v0.1.0`); bez
niego jest skrot commita. Tagi `server-v...` sa dla serwera i do firmware
nie trafiaja.

**Historia** (Telegraf + InfluxDB + Grafana w Dockerze):

```sh
cd tools/telemetry && docker compose up -d
```

Grafana pod http://localhost:3001 (admin / flora-admin), dashboard
"Flora robot". Wersja na serwer (broker z TLS i haslami, Grafana i
panel za HTTPS): `tools/server/README.md`. Hasla domyslne sa tylko do laptopa - na serwer ustaw wlasne
w `tools/telemetry/.env` (`INFLUX_PASSWORD`, `INFLUX_TOKEN`, `GRAFANA_PASSWORD`).

## Glowica w sieci

Glowica ma wlasne WiFi i polaczenie z brokerem (`node/main/head_net.c`),
niezalezne od UART-u w maszcie - da sie ja debugowac bez kabla i takze wtedy,
gdy lacze z bryla nie dziala. Ten sam login co bryla (`robot1`), ta sama baza
tematow, osobne nazwy:

| Temat | Co |
|---|---|
| `headstatus` | `online` / `offline` (retain + testament) |
| `headnet` | siec, w ktorej glowica faktycznie jest (retain) |
| `head/log` | logi W i E, caly start, wiecej na zadanie |
| `head/boot` | wersja, powod restartu, licznik startow |
| `head/ota` | stan aktualizacji |
| `headcmd/<x>` | komendy, odpowiedz w `headack/<x>` |

Komendy: `log` (`"slow D"`), `reboot`, `ota` (`latest` albo `head-v1.2.0`),
`config/<klucz>` (`wifi_ssid`, `wifi_pass`, `mqtt_uri`, `mqtt_user`,
`mqtt_pass`; `-` kasuje, dziala po restarcie).

```sh
mosquitto_sub -t 'flora/robot1/head/log' -v
mosquitto_pub -t flora/robot1/headcmd/log -m 'slow D'
```

W panelu: kropka "glowica" u gory, karty "Start glowicy" i "Glowica: serwis
i OTA", a logi obu jednostek sa na jednej liscie z filtrem.

**Pierwsze uruchomienie.** Haslo brokera glowica trzyma we wlasnym NVS, wiec
trzeba je wpisac raz: bez hasla glowica laczy sie z brokerem na Macu
(krok 1 w "Debug przez MQTT"), tam `headcmd/config/mqtt_pass`, potem
`headcmd/reboot`. Wspolne klocki z bryla: `components/flora_net`,
`flora_diag`, `flora_ota`. Wylacznik: `FLORA_HEAD_NET_DEFAULT` w
`flora_head_board.h`.

## Aktualizacja przez siec (OTA)

Bryla ma dwa sloty aplikacji (`hub/partitions.csv`). Nowa wersja laduje do
wolnego, a stara zostaje jako zapas:

1. `git tag hub-v1.2.0 && git push origin hub-v1.2.0` - CI buduje firmware i
   wrzuca go na serwer (`tools/server/README.md`, sekcja OTA).
2. Panel, karta "Aktualizacja (OTA)": "aktualizuj do najnowszej" albo
   konkretna wersja. Naped i pompka musza stac.
3. Robot pobiera po HTTPS z serwera, sprawdza SHA-256 z manifestem i sie
   restartuje. Postep i wynik na `tele/ota`.
4. Nowa wersja startuje "na probe": potwierdza sie sama po minucie stabilnego
   polaczenia z brokerem. Bez polaczenia przez 5 min albo po awarii przed
   potwierdzeniem bootloader wraca do poprzedniej, a `tele/boot` pokazuje ja
   w `rolled_back`.

Glowica dziala tak samo, z wlasnymi tagami: `git tag head-v0.1.0`, karta
"Glowica: serwis i OTA" w panelu, postep na `head/ota`, sloty w
`node/partitions.csv`. Nic jej nie blokuje (nie ma napedu ani pompki).

Tablicy partycji nie da sie zmienic przez OTA. Zmiana `hub/partitions.csv`
albo `node/partitions.csv` oznacza flashowanie kablem. NVS lezy w tym samym miejscu co w dawnym ukladzie,
wiec przejscie na OTA nie kasuje hasla brokera ani kalibracji.

## Podglad kamery i zbieranie danych

Glowica w trybie podgladu stawia serwer HTTP i nadaje strumien MJPEG. Adres
pojawia sie w logu po starcie (`./dev.sh node monitor`):

```
http://<ip-glowicy>/      zywy obraz w przegladarce
http://<ip-glowicy>/jpg   jedna klatka, np. curl -o kadr.jpg http://<ip>/jpg
```

**Domyslnie obraz NIE jest dostepny przez siec.** Glowica wstaje bez WiFi i
bez serwera HTTP: obrazu nikt nie oglada, a jedynym odbiorca jest detektor
przeszkod. Radio na solarnej glowicy to najwiekszy pojedynczy pobor, a serwer
HTTP ma wyzszy priorytet niz wizja i walczy z nia o kamere (zmierzone: przy
otwartej stronie czas na klatke skakal z 233 ms na 1728 ms). Linker wyrzuca
wtedy caly stos sieciowy, wiec obraz aplikacji schodzi z 1034 kB do 398 kB.

Podglad wlacza sie przez `FLORA_HEAD_CAM_NET_DEFAULT 1` w `flora_head_board.h`
i przeflashowanie - do wycelowania kamery, zebrania klatek albo ustawienia jej
wysokosci. Wtedy dopiero dziala ponizsze:

Kamera przyjmuje JEDEN format na uruchomienie, wiec glowica ma dwa tryby i
przelacza je przez `http://<ip>/mode?v=jpeg` albo `?v=raw` (zapis do NVS i
restart, okolo dwoch sekund):

| tryb | do czego | endpointy |
|---|---|---|
| `jpeg` | celowanie kamery, ocena ostrosci | `/stream`, `/jpg` |
| `raw` | zbieranie zbioru, 320x240 RGB565 | `/raw` |

Zbior zbieramy w trybie **raw**, nie JPEG: kompresja podprobkowuje chrominancje
4:2:0 i doklada artefakty blokow, czyli psuje dokladnie ten sygnal, na ktorym
stoi wykrywanie przeszkod. Prototyp na Macu musi widziec te same bajty, ktore
zobaczy pozniej algorytm na ESP.

## Narzedzia wizyjne (`tools/vision/`)

Zadnych zaleznosci z pip - sama biblioteka standardowa Pythona i `mosquitto_sub`
z brew.

```sh
# zbieranie: klatki + migawka telemetrii z MQTT do kazdej
collect.py --host 192.168.1.42 --surface kostka --light slonce --raw
collect.py --host 192.168.1.42 --surface beton --light cien --raw --no-mqtt

# prototyp wykrywania: nakladka PNG + linia JSON na klatke
ground.py data/20261101-kostka-slonce/*.rgb565

# syntetyczne klatki o znanej odpowiedzi, do testow bez kamery
synth.py /tmp/test.rgb565 --joints --shadow 90 --obstacle -50,80,24
```

`ground.py` pracuje na siatce POLARNEJ wokol srodka kadru, bo kamera patrzy
prosto w dol: PIERSCIEN to odleglosc (0 najblizej), WYCINEK to kierunek
(16 sztuk, od lewej do prawej, jak `sectors[]` w kontrakcie). W wyniku `12`
znaczy czysto do konca zasiegu, a `-1` nieznane. Przelacznik `--grid` rysuje
granice i numery wycinkow wprost na kadrze - bez tego trzeba liczyc wycinki
palcem po ekranie. Sesje lezą w `tools/vision/data/` i NIE sa w repo.

## Testy hostowe

Filtry, kalibracje, regulator i logika funkcji autonomicznych to czysty C -
sprawdzane na komputerze, takze
w CI przy kazdym pushu (`.github/workflows/tests.yml`), z AddressSanitizer
i UBSan:

```sh
sh tools/host_tests.sh
```

## Nagrywanie i odtwarzanie przejazdow (`tools/rec/`)

Bryla na `cmd/rec on` wysyla na `rec/data` surowe wejscia nawigacji z kazdego
taktu (enkodery, kurs i zyro z glowicy, slonce, znaczniki). Na komputerze ten
sam kod filtra (`components/flora_nav`, `flora_navcore`) liczy je od nowa -
bez zmian wychodzi to samo co na robocie, a ze zmienionym strojeniem albo
kalibracja widac, co by bylo, na tym samym przejezdzie.

```sh
tools/rec/record.py --start -o kwadrat.log      # Ctrl+C konczy
cd components/flora_nav/host
cc -O2 -Wall -I../include -o replay replay.c ../flora_navcore.c \
   ../flora_ekf.c ../flora_sun.c ../flora_sungate.c -lm
./replay --end "0 0" kwadrat.log                 # blad zamkniecia kazdego wariantu
./replay --head-floor 6 --deadband 3 kwadrat.log # inne strojenie
./replay --csv traj.csv kwadrat.log && ../../../tools/rec/plot.py traj.csv --tags kwadrat.log
sh replay_test.sh                                # test toru na syntetycznym nagraniu
```

Format linii: `components/flora_nav/include/flora_navlog.h`. Nagrania nie sa w repo.

## Wykrywanie przeszkod

Modul tagcam (kamera 160 stopni w dol) liczy 16 odleglosci i wysyla je
przez glowice w dol jako `FLORA_MSG_OBSTACLES` (`components/flora_ground`
plus `tagcam/main/main.c`, 4 Hz). Bryla publikuje je na `head/obstacles`.
Do 21.11.2026 robila to glowica, a tagcam szukal znacznikow - role kamer
zostaly zamienione.

Nie uczymy sie, jak wyglada przeszkoda - w kazdej klatce od nowa uczymy sie,
jak wyglada PODLOZE tuz przy kamerze, i szukamy, gdzie przestaje tak wygladac.
Dlatego to samo dziala na kostce, betonie i trawie bez zadnego uczenia.
Porownanie idzie po BARWIE, nie po jasnosci, zeby cien nie byl przeszkoda.

Zanim sektory zaczna niesc centymetry, trzeba zmierzyc wysokosc obiektywu nad
ziemia i wpisac ja w `FLORA_HEAD_CAM_HEIGHT_MM`. Bez tego ida jako "nie wiem".

Rdzen algorytmu nie zalezy od ESP-IDF i kompiluje sie zwyklym gcc, co sluzy
do sprawdzania, czy wersja na robocie liczy to samo co prototyp:

```sh
cd components/flora_ground/host
cc -O2 -I../include -o runner runner.c ../flora_ground.c -lm
./runner --r-in 2 ../../../tools/vision/data/<sesja>/*.rgb565
```

Po KAZDEJ zmianie algorytmu porownaj wynik z `tools/vision/ground.py` na tych
samych klatkach. Uwaga: harness NIE wykryje bledow pamieci, bo na komputerze
stos ma megabajty - tak przeszlo przepelnienie stosu, ktore na ESP wywalalo
zadanie po dwoch sekundach.

## Bufor telemetrii (domyslnie WLACZONY)

Bez polaczenia z brokerem bryla zapisuje pomiary warunkow do partycji flash
`spool` (4 MB) i wysyla je po powrocie sieci na `buf/<temat>` z polem `ts`.
Telegraf zapisuje je z czasem pomiaru w tych samych seriach co na zywo, wiec
w Grafanie nie ma luki. Szczegoly: `hub/main/hub_spool.h`,
`components/flora_spool/include/flora_spool.h`, architektura rozdzial 11.2.

```sh
mosquitto_sub -t 'flora/robot1/tele/spool' -v     # pending, dropped, oldest_s
mosquitto_sub -t 'flora/robot1/buf/#' -v          # wysylane zaleglosci
mosquitto_pub -t flora/robot1/cmd/config/spool_s -m 300   # rzadziej, dluzej
mosquitto_pub -t flora/robot1/cmd/config/spool_en -m 0    # wylacza zapis
```

Partycja wymaga tablicy partycji z `hub/partitions.csv` - po jej zmianie
bryle wgrywa sie kablem. Bez partycji bufor sie nie wlacza (ostrzezenie
w logu), reszta dziala jak dawniej. Test: [`TESTY_RECZNE.md`](TESTY_RECZNE.md),
punkt 9.

## Funkcje autonomiczne (domyslnie WYLACZONE)

Kod petli wysokiego poziomu jest w firmware bryly, ale kazda funkcja ma
wlasny przelacznik w NVS i po wgraniu wszystkie sa na 0 - robot zachowuje
sie jak bez nich. Wlaczanie pojedynczo, bez flashowania:

```sh
mosquitto_pub -t flora/robot1/cmd/config/guard_en -m 1
mosquitto_sub -t 'flora/robot1/config_auto' -v    # stan przelacznikow
```

| Przelacznik | Co wlacza | Logika (czysty C, test hostowy) | Na robocie | Stan |
|---|---|---|---|---|
| `guard_en` | straznik napedu: weto przeszkod (kamera, sonary), przechyl, napiecie, stare dane | `flora_guard` | `hub_safety` | `tele/safety` |
| `pilot_en` | jazda do punktu: `cmd/goto "x y [th]"`, `cmd/turn "th"` | `flora_pilot` | `hub_pilot` | `tele/pilot` |
| `water_en` | podlewanie z histereza wilgotnosci | `flora_water` | `hub_water` | `tele/water` |
| `mission_en` | szukanie slonca: ucieczka z cienia w granicach obszaru roboczego (paliki albo `cmd/area`) | `flora_seek`, `flora_mission` | `hub_mission` | `tele/mission` |
| `sleep_en` | gleboki sen i wylaczanie masztu wg napiecia i pory | `flora_energy` | `hub_power` | `tele/energy` |
| `mdd_key_en` | klucz 12 V sterownika MDD10A na GPIO42 | - | `hub_power` | - |

Progi i pelna lista kluczy: `hub/main/hub_autocfg.h`. Opis kazdego modulu
w jego naglowku. Kolejnosc wlaczania i testy: [`TESTY_RECZNE.md`](TESTY_RECZNE.md), punkt 8.

Wszystkie zadania mocy na silniki ida przez `hub_drive` (`hub_drive_set_power`,
`hub_drive_set_speed`), ktory pyta straznika o zgode - takze reczna jazda
z panelu i kalibracje. Przy `guard_en = 0` straznik zawsze sie zgadza.

Spiacego robota wylacza sie wiadomoscia z retain, ktora odbierze po
najblizszym wybudzeniu:
`mosquitto_pub -r -t flora/robot1/cmd/config/sleep_en -m 0`.

## Stan

Bryla ma naped z petla predkosci, odometrie i EKF pozycji, pomiar pradu,
czujniki (gleba, poziom wody, dalmierze, DS18B20), telemetrie MQTT, OTA
i zdalne sterowanie z panelu. Glowica ma fuzje kursu, kompas sloneczny,
BME280, oba lacza UART i kamere pozioma 68 stopni, ktora wykrywa znaczniki
AprilTag (`node/main/head_tags.c`). Osobna plytka w maszcie (tagcam) ma
kamere OV5640 160 stopni patrzaca w dol i wykrywa przeszkody: 16 sektorow
idzie przez glowice do bryly (centymetry dopiero po wpisaniu wysokosci
obiektywu).

Petle wysokiego poziomu (straznik, jazda do punktu, podlewanie, szukanie
slonca, sen) sa napisane i przetestowane na komputerze, ale NIE sprawdzone
na sprzecie i domyslnie wylaczone - patrz wyzej.

**Uwaga przy uruchamianiu testu napedu: kola musza byc w powietrzu.**
