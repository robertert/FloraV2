# Przewodnik pracy z projektem

Budowanie, zdalny debug, aktualizacje i narzędzia. Jak to działa w środku:
[`ARCHITEKTURA.md`](ARCHITEKTURA.md). Kalibracje:
[`TESTY_RECZNE.md`](TESTY_RECZNE.md). Serwer:
[`../tools/server/README.md`](../tools/server/README.md).

## Budowanie i wgrywanie

Wymagane ESP-IDF **v6.1**. `dev.sh` sam ładuje środowisko i znajduje port.

```sh
./dev.sh hub build      # bryła
./dev.sh node fm        # głowica: build, flash, monitor (wyjście Ctrl+])
./dev.sh tagcam fm      # kamera przeszkód
./dev.sh help           # wszystkie komendy
FLORA_PORT=/dev/cu.usbmodem101 ./dev.sh hub fm    # gdy podłączone są dwie płytki
```

- Zmiana `partitions.csv` wymaga wgrania kablem, OTA jej nie przeniesie.
- Przy USB w głowicy i zasilaniu z bryły są dwa źródła na szynie 5 V. Odepnij
  żyłę 5 V w J1 albo czytaj logi przez MQTT.
- Płytki w maszcie mają wspólną szynę 5 V. Przepięcie kabla między nimi nie
  odcina zasilania.

## Debug przez MQTT

```sh
mosquitto -c tools/dashboard/mosquitto.conf -v       # broker na Macu
mosquitto_sub -t 'flora/robot1/#' -v                 # wszystko
mosquitto_pub -t flora/robot1/cmd/pump -m on         # komenda
cd ui && npm install && npm run dev                  # panel, http://localhost:5173
```

| Temat | Co |
|---|---|
| `tele/*`, `head/*` | pomiary i stan bryły oraz głowicy |
| `tele/log`, `head/log` | ostrzeżenia i błędy, także sprzed połączenia |
| `tele/boot`, `head/boot` | wersja, powód restartu, licznik startów |
| `cmd/<x>` -> `ack/<x>` | komendy bryły |
| `headcmd/<x>` -> `headack/<x>` | komendy głowicy |
| `camcmd/<x>` -> `camack/<x>` | komendy kamery przeszkód, po `headcmd/cam_wifi <s>` |

Pełna lista komend i kluczy: [`ARCHITEKTURA.md`](ARCHITEKTURA.md), rozdział 16.

**Ustawienia zdalnie:** `cmd/config/<klucz> <wartość>`, `-` kasuje. Sieć i broker
działają po restarcie. Przy złych danych robot wraca do poprzedniej sieci.

**Robot bez WiFi** (nowy, po resecie albo `erase-flash`) czeka na Bluetooth:
aplikacja albo `tools/ble/flora_ble.py`. Robot bez partycji `fctry` traci po
`erase-flash` także hasło i kod parowania, wtedy trzeba mu wgrać `fctry.bin`
(`tools/factory/new_robot.py`).

**Śpiącego robota** wybudza na stałe wiadomość z retain:
`mosquitto_pub -r -t flora/robot1/cmd/config/sleep_en -m 0`.

**Historia lokalnie:** `cd tools/telemetry && docker compose up -d`, Grafana na
http://localhost:3001. Domyślne hasła są tylko do laptopa.

## Aktualizacja przez sieć (OTA)

```sh
git tag hub-v1.2.0 && git push origin hub-v1.2.0     # też head-v..., cam-v...
```

1. CI buduje program i wrzuca go na serwer.
2. W panelu, karta "Aktualizacja (OTA)", wybierasz wersję. Napęd i pompka muszą stać.
3. Robot sprawdza SHA-256 i startuje w nowej wersji na próbę. Potwierdza ją po
   minucie połączenia z brokerem. Po awarii albo 5 min bez połączenia wraca do
   poprzedniej, co widać w polu `rolled_back` na `tele/boot`.

## Testy na komputerze

```sh
sh tools/host_tests.sh          # algorytmy, ASan i UBSan, to samo w CI
sh tools/analysis/sim_mc.sh 1   # symulacja szukania słońca i granic obszaru
cd ui && npm test               # wspólny rdzeń panelu i aplikacji
```

Testy na komputerze nie wykryją przepełnienia stosu zadania na ESP, bo tam stos
ma kilka kB, a na komputerze megabajty.

## Nagrywanie i odtwarzanie przejazdów

Robot zapisuje surowe wejścia filtra pozycji, a komputer liczy je od nowa tym
samym kodem. Można więc sprawdzić inne nastawy na tym samym przejeździe.

```sh
tools/rec/record.py --start -o przejazd.log          # Ctrl+C kończy
cd components/flora_nav/host
cc -O2 -Wall -I../include -o replay replay.c ../flora_navcore.c \
   ../flora_ekf.c ../flora_sun.c ../flora_sungate.c -lm
./replay --end "0 0" przejazd.log                    # błąd każdego wariantu
./replay --csv traj.csv przejazd.log && ../../../tools/rec/plot.py traj.csv
```

Telemetrię z wybranego czasu zrzuca do CSV `tools/telemetry/export_run.py`.

## Kamery

**Przeszkody.** `headcmd/cam_wifi 600` włącza na 10 min WiFi modułu. Strona
`http://<adres>/` (adres jest w logu) pokazuje obraz z nakładką detektora.

**Znaczniki.** Podgląd głowicy jest domyślnie wyłączony, bo spowalnia
wykrywanie. Włącza go `FLORA_HEAD_CAM_NET_DEFAULT 1` w `flora_head_board.h`.

**Zmiana algorytmu przeszkód.** Wersja w C musi dawać to samo co prototyp
w Pythonie. Porównaj je na tych samych klatkach:

```sh
tools/vision/ground.py dane/*.rgb565
cd components/flora_ground/host
cc -O2 -I../include -o runner runner.c ../flora_ground.c -lm && ./runner dane/*.rgb565
```

Klatki zbiera `tools/vision/collect.py`, zawsze z `--raw`, bo kompresja JPEG
zmienia barwy, na których działa detektor.
