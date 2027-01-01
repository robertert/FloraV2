# Instrukcja uruchomienia

Skrocona kolejnosc krokow od pustego serwera i niezaprogramowanego robota do
pracy w ogrodzie. Szczegoly sa w dokumentach podlinkowanych przy krokach.

## 1. Serwer

Potrzebny jest serwer wirtualny z systemem Ubuntu i zainstalowanym srodowiskiem
Docker.

1. Skopiuj katalog `tools/server/` na serwer i przygotuj obrazy `flora-*`.
2. Na serwerze uruchom skrypt z nazwa domeny i adresem e-mail:
   ```sh
   sudo ./setup.sh <domena> <email>
   ```
   Skrypt generuje hasla, zaklada konta w brokerze MQTT, uzyskuje certyfikat TLS
   i uruchamia uslugi.

Kolejne wersje serwera wdraza GitHub Actions po oznaczeniu wersji w repozytorium.
Pelny opis, lacznie z obrazami i odnawianiem certyfikatu:
[`../tools/server/README.md`](../tools/server/README.md).

## 2. Oprogramowanie robota

Potrzebne jest srodowisko ESP-IDF w wersji 6.1. Adres serwera jest wkompilowany
w firmware (`FLORA_MQTT_URI_DEFAULT` w
`components/flora_board/include/flora_board.h`), wiec przy wlasnym serwerze
trzeba go zmienic przed budowaniem.

1. Utworz numer seryjny i haslo robota:
   ```sh
   pip install segno
   python tools/factory/new_robot.py
   ```
   Skrypt zapisuje pliki w `~/flora-robots/<numer>/` i wypisuje gotowe polecenia
   do zalozenia konta na serwerze oraz do wgrania partycji `fctry` na bryle
   i glowice.
2. Zaprogramuj wszystkie trzy jednostki przewodem USB:
   ```sh
   ./dev.sh hub fm       # bryla
   ./dev.sh node fm      # glowica
   ./dev.sh tagcam fm    # kamera przeszkod
   ```
3. Wgraj partycje `fctry` na bryle i glowice poleceniami wypisanymi w kroku 1.

Kolejne wersje mozna wgrywac zdalnie (OTA):
[`PRZEWODNIK.md`](PRZEWODNIK.md). Testy logiki na komputerze uruchamia
`sh tools/host_tests.sh`.

## 3. Pierwsze uruchomienie i kalibracje

Dane sieci WiFi przekazuje sie robotowi przez Bluetooth z aplikacji na telefon.
Nastepnie z panelu WWW wykonuje sie kalibracje w kolejnosci:

1. offset zyroskopu,
2. poziom plytki glowicy,
3. magnetometr,
4. srednice kol,
5. rozstaw kol,
6. ponownie srednice kol,
7. nastawy regulatora predkosci,
8. polozenie i ogniskowa kamery znacznikow,
9. miejsce pracy,
10. wydajnosc pompy,
11. progi wilgotnosci gleby.

Wyniki zapisuja sie w pamieci nieulotnej robota. Przebieg kalibracji krok po
kroku: [`TESTY_RECZNE.md`](TESTY_RECZNE.md).

## 4. Obszar roboczy

W naroznikach obszaru ustaw paliki ze znacznikami AprilTag z rodziny tag36h11
o boku 300 mm i wprowadz ich polozenie do mapy robota. Funkcje autonomiczne
(straznik napedu, jazda do punktu, podlewanie, szukanie slonca i zarzadzanie
energia) sa domyslnie wylaczone. Wlacza sie je osobnymi przelacznikami w panelu
WWW.
