# Doniczka-robot - opis architektury systemu

Przeglad projektu po angielsku: [`README.md`](../README.md); praktyczny przewodnik: [`PRZEWODNIK.md`](PRZEWODNIK.md).

Dokument opisuje kompletną architekturę projektu: sprzęt, oprogramowanie
wbudowane trzech jednostek, protokoły komunikacyjne, algorytmy nawigacji,
wizji i autonomii, infrastrukturę serwerową, narzędzia oraz metodykę testów.
Jest punktem wyjścia do pracy inżynierskiej (AGH, termin styczeń 2027).

Stan opisu: 9.12.2026, gałąź `main` (wersja kontraktu
wiadomości `FLORA_MSGS_VERSION 5`). Miejsca, w których obecny stan jest
tymczasowy, są oznaczone wprost.

---

## Spis treści

1. [Cel i założenia](#1-cel-i-założenia)
2. [Przegląd architektury](#2-przegląd-architektury)
3. [Sprzęt](#3-sprzęt)
4. [Organizacja oprogramowania](#4-organizacja-oprogramowania)
5. [Komunikacja między jednostkami](#5-komunikacja-między-jednostkami)
6. [Firmware bryły (jednostka dolna)](#6-firmware-bryły-jednostka-dolna)
7. [Firmware głowicy masztu](#7-firmware-głowicy-masztu)
8. [Moduł kamery przeszkód (tagcam)](#8-moduł-kamery-przeszkód-tagcam)
9. [Nawigacja: estymacja pozycji](#9-nawigacja-estymacja-pozycji)
10. [Funkcje autonomiczne](#10-funkcje-autonomiczne)
11. [Łączność zewnętrzna: WiFi, MQTT, OTA](#11-łączność-zewnętrzna-wifi-mqtt-ota)
12. [Infrastruktura serwerowa i CI/CD](#12-infrastruktura-serwerowa-i-cicd)
13. [Narzędzia deweloperskie](#13-narzędzia-deweloperskie)
14. [Testy i weryfikacja](#14-testy-i-weryfikacja)
15. [Bezpieczeństwo działania](#15-bezpieczeństwo-działania)
16. [Kluczowe decyzje projektowe](#16-kluczowe-decyzje-projektowe)
17. [Ograniczenia, stan prac i dalszy rozwój](#17-ograniczenia-stan-prac-i-dalszy-rozwój)
18. [Załączniki](#18-załączniki)

---

## 1. Cel i założenia

**Cel:** autonomiczna, solarna, mobilna doniczka, która sama jeździ po
trawniku za słońcem, mierzy warunki środowiskowe i podlewa roślinę.

**Wymagania funkcjonalne:**

- jazda po nierównym terenie (trawa, kostka, beton) z napędem różnicowym,
- znajomość własnej pozycji w ogrodzie (lokalizacja względem palików ze
  znacznikami AprilTag, odometria, kurs magnetyczny i słoneczny),
- wykrywanie przeszkód i zatrzymywanie się przed nimi,
- ocena nasłonecznienia i ucieczka z cienia w obrębie zadanego obszaru,
- pomiar wilgotności gleby i automatyczne podlewanie z własnego zbiornika,
- gospodarka energią: bateria LiFePO4 ładowana panelem 20 W, tryby
  oszczędzania i głęboki sen,
- zdalny podgląd, sterowanie, konfiguracja i aktualizacja firmware przez sieć.

**Założenia niefunkcjonalne, które ukształtowały architekturę:**

- **bezpieczeństwo przede wszystkim** - każda funkcja autonomiczna ma osobny
  przełącznik, dzięki czemu można ją uruchamiać i sprawdzać na sprzęcie
  pojedynczo; wszystkie żądania mocy do silników przechodzą przez jedno
  wąskie gardło ze strażnikiem,
- **weryfikowalność na komputerze** - cała logika (filtry, kalibracje,
  regulatory, decyzje autonomii, wizja) to czysty C bez zależności od
  ESP-IDF, testowany na hoście i w CI,
- **odtwarzalność** - przejazdy można nagrać i przeliczyć na komputerze tym
  samym kodem filtra, bit w bit,
- **konfiguracja bez flashowania** - kalibracje i progi w NVS, zmieniane
  przez MQTT,
- **niski pobór energii** - radio i kamera to największe odbiorniki, więc
  są wyłączane, gdy nie są potrzebne.

---

## 2. Przegląd architektury

### 2.1 Jednostki

System składa się z trzech mikrokontrolerów ESP32-S3 w robocie oraz
serwera w chmurze:

| Jednostka | Katalog | Płytka | Rola |
|---|---|---|---|
| **Bryła** (jednostka dolna) | `hub/` | ESP32-S3 DevKitC-1 N16R8 | napęd, odometria, EKF pozycji, zasilanie, podlewanie, czujniki dolne, autonomia, telemetria MQTT |
| **Głowica masztu** | `node/` | Freenove ESP32-S3 WROVER CAM | IMU i kurs (filtr Kalmana), kalibracja magnetometru, kompas słoneczny, BME280, kamera pozioma 68 st z wykrywaniem AprilTag, przekaźnik ramek tagcamu |
| **Tagcam** (moduł kamery przeszkód) | `tagcam/` | Freenove ESP32-S3 WROVER CAM | kamera 160 st patrząca w dół, wykrywanie wolnej przestrzeni w 16 sektorach |
| **Serwer** (VPS) | `tools/server/` | Ubuntu 24.04 + Docker | broker MQTT z TLS, InfluxDB, Telegraf, Grafana, panel WWW, pliki OTA |

Nazwy katalogów `hub` i `node` pochodzą z wcześniejszej wersji projektu:
`hub` to jednostka DOLNA, `node` to GŁOWICA.

### 2.2 Schemat blokowy

```
                                  INTERNET
                                     |
                    +----------------+-----------------+
                    |  SERWER (VPS, Docker)             |
                    |  Caddy (HTTPS) - Mosquitto (TLS)  |
                    |  Telegraf -> InfluxDB -> Grafana  |
                    |  panel WWW, pliki OTA             |
                    +----------------+-----------------+
                                     | MQTT/TLS 8883, HTTPS
                     WiFi            |             WiFi
          +--------------------------+--------------------------+
          |                                                     |
 +--------+---------------------------+      +------------------+-----------+
 | GŁOWICA MASZTU (node/)             |      | BRYŁA (hub/)                 |
 | ESP32-S3 CAM                       |      | ESP32-S3 DevKitC-1           |
 |  ICM-20948 (akc+żyro+mag)          | UART | Cytron MDD10A + 2x JGB37-520 |
 |  4x VEML7700 przez TCA9548A        |<====>|  enkodery Halla (PCNT)       |
 |  BME280                            |maszt |  INA226 (szyna 12 V)         |
 |  kamera 68 st -> AprilTag          |      |  3x JSN-SR04T (sonary)       |
 |  filtr Kalmana kursu               |      |  czujnik gleby, XKC-Y25      |
 +--------+---------------------------+      |  DS18B20, pompka (D4184)     |
          | UART (w maszcie)                 |  klucz 12 V masztu, MDD10A   |
 +--------+---------------------------+      |  EKF pozycji, autonomia      |
 | TAGCAM (tagcam/)                   |      +------------------------------+
 | ESP32-S3 CAM, kamera 160 st w dół  |               |
 | flora_ground -> 16 sektorów        |      Bateria LiFePO4 4S 12 Ah
 +------------------------------------+      Panel 20 W, ładowarka CN3722
```

**Topologia łącza:** w maszcie biegnie tylko JEDEN kabel w dół. Tagcam nie
ma własnego połączenia z bryłą - rozmawia z głowicą, a głowica przekazuje
jego ramki dalej:

```
TAGCAM --UART 115200--> GŁOWICA --UART--> BRYŁA --WiFi/MQTT--> SERWER
```

### 2.3 Podział odpowiedzialności

Podział jednostek wynika z fizyki i z ograniczeń zasobów:

- **IMU i magnetometr na maszcie**, z dala od silników i prądów napędu,
  które zakłócają pole magnetyczne. Maszt ma blokadę obrotu, więc
  orientacja czujnika względem bryły jest stała, a kalibracja twardego
  żelaza ma sens.
- **Kompas słoneczny na szczycie masztu**, gdzie nic go nie zasłania.
- **Dwie kamery na dwóch procesorach**, bo sterownik `esp32-camera`
  przyjmuje jedną konfigurację na układ, a AprilTag i wykrywanie przeszkód
  potrzebują innego formatu (szarość / RGB565), innego obiektywu (68 st
  w poziomie / 160 st w dół) i każde zjada sporo CPU i PSRAM.
- **EKF pozycji i autonomia w bryle**, bo tam są enkodery, napęd i strażnik
  - pętla sterowania ma krótką drogę do silników, a głowica może być
  odłączona od zasilania bez utraty pozycji.
- **Pomiary surowe w dół, nie gotowe wyniki** - kamera AprilTag wysyła
  odległość, azymut i jakość, a nie pozycję robota; głowica wysyła kurs
  razem z jego niepewnością. Filtr w bryle sam waży każdą informację.

Role kamer zamieniono 21.11.2026: wcześniej głowica wykrywała przeszkody,
a tagcam znaczniki. Algorytmy przeniesiono bez zmian.

**Kamery pracują tylko w jeździe i przy ustalaniu pozycji** (`hub_cams`).
Bryła uznaje je za potrzebne, gdy jest niezerowe żądanie ruchu kół (także
odrzucone przez strażnika), pilot jest zajęty (dojazd, obrót, skan palików
z postojami) albo enkodery pokazują ruch, i jeszcze 15 s po ostatnim z tych
zdarzeń - tyle obejmuje postój po zatrzymaniu, z którego filtr bierze
znaczniki. Poza tym obie kamery są deinicjalizowane (XCLK wyłączony): nie
grzeją się i nie pobierają prądu. Pierwsza jazda po uśpieniu czeka ok. 1 s
na kamerę przeszkód - w tym czasie strażnik (bit CAM) nie puszcza jazdy
w przód, obrót i tył działają. Do kalibracji kamery na postoju:
`cmd/cams <s>` (domyślnie 600 s), `cmd/cams auto` wraca do automatu.
Stan: `head/cam` pola `active` (tagcam) i `want` (maska z bryły).

---

## 3. Sprzęt

### 3.1 Bryła (jednostka dolna)

**Mikrokontroler:** ESP32-S3 DevKitC-1 N16R8 (16 MB flash, 8 MB PSRAM).
Mapa pinów w jednym miejscu: `components/flora_board/include/flora_board.h`.

**Napęd:**

- 2 silniki DC JGB37-520 z przekładnią 270:1 i enkoderem Halla 11 PPR na
  wale silnika,
- sterownik Cytron MDD10A w trybie znak-moduł (PWM + DIR, logika 3,3 V),
- dekodowanie enkoderów x4 na sprzętowym liczniku PCNT:
  `11 * 4 * 270 = 11880` zliczeń na obrót koła,
- skuteczna średnica koła 124 mm (nominalnie 130 mm, guma ugina się pod
  ciężarem; zmierzone trzema przejazdami), rozstaw kół 384,7 mm po
  kalibracji `track_cal` (domyślnie 390 mm),
- droga na zliczenie: `pi * 124 / 11880 = ok. 0,033 mm`.

Poprawka średnicy siedzi w średnicy, a nie w przełożeniu, mimo że
matematycznie dają to samo: 270:1 to fakt produkcyjny, a promień toczny
zależy od obciążenia i podłoża (zbiornik 2-3 l wody opróżnia się w ciągu
dnia, robot jest przez to lżejszy o 2-3 kg).

**Czujniki bryły:**

| Czujnik | Interfejs | Pin | Uwagi |
|---|---|---|---|
| INA226 + bocznik R010 | I2C (SDA 8, SCL 9) | - | prąd i napięcie szyny 12 V; sufit pomiaru 8,19 A |
| 3x JSN-SR04T / AJ-SR04M | wspólny TRIG 13, ECHO 14 / 21 / 47 | - | A i B przód, C tył; strefa martwa ok. 20-25 cm |
| pojemnościowy czujnik gleby v1.2 | ADC1 kanał 0 | GPIO1 | kalibracja dwupunktowa: sucho 3340, mokro 1125 |
| XKC-Y25 NPN | GPIO z podciąganiem | GPIO10 | bezkontaktowy poziom wody (stan niski = woda), filtr na chlupanie |
| DS18B20 | 1-Wire na RMT | GPIO41 | temperatura, 4,7 k do 3,3 V |

**Elementy wykonawcze:**

| Element | Pin | Uwagi |
|---|---|---|
| pompka perystaltyczna przez moduł D4184 | GPIO40 | 10 k do masy, żeby nie ruszała przy resecie |
| klucz 12 V masztu (IRF4905 + 2N3904) | GPIO39 | odcina przetwornicę XL4015 zasilającą maszt |
| klucz 12 V sterownika MDD10A | GPIO42 | MDD10A bierze ok. 50 mA w spoczynku |
| silniki: PWM L/R, DIR L/R | 6, 4 / 7, 5 | |
| enkodery L (A/B), R (A/B) | 17/18, 15/16 | |
| UART do głowicy | TX 11, RX 12 | |

**Piny wyłączone z użycia** (zapisane w nagłówku): strapping (0, 3, 45, 46; na 0 tylko odczyt przycisku BOOT),
USB (19, 20), PSRAM (35-37), konsola UART0 (43, 44), dioda RGB (38, 48).

**Zasilanie:**

- bateria LiFePO4 4S, 12,8 V nominalnie, 12 Ah,
- panel słoneczny 20 W, ładowarka CN3722 (MPPT) z diodą 1N5822,
- przetwornice: MP1584 (5 V / 3,3 V dla logiki), XL4015 dla masztu (5 V),
- osobne szyny: `+12V`, `+12V-Silniki` (za kluczem MDD10A), `+5V`,
  `+5V-Maszt` (za kluczem masztu).

### 3.2 Maszt: głowica

**Płytka:** Freenove ESP32-S3 WROVER CAM (N16R8). Interfejs kamery DVP
zajmuje piny 4-13, 15-18, więc I2C czujników jest na 21/47, a łącza UART
na 38-42. Mapa pinów: `components/flora_head_board/include/flora_head_board.h`.

**Magistrala I2C (100 kHz, z myślą o dłuższych przewodach pod kopułą):**

| Układ | Adres | Funkcja |
|---|---|---|
| ICM-20948 (Adafruit) | 0x69 (0x68 ze zworką) | akcelerometr, żyroskop, magnetometr AK09916 |
| AK09916 | 0x0C | magnetometr, widoczny po włączeniu trybu bypass |
| BME280 | 0x76 | ciśnienie, temperatura, wilgotność |
| TCA9548A | 0x70 | multiplekser I2C dla 4 x VEML7700 |
| 4x VEML7700 | 0x10 (stały) | krzyż kompasu słonecznego, kanały muxa 7, 6, 1, 0 (N, E, S, W = przód, prawo, tył, lewo) |

VEML7700 ma adres zapisany na stałe, dlatego potrzebny jest multiplekser.
Para operacji "wybierz kanał, odczytaj" nie jest niepodzielna, więc
wszystkie VEML-e obsługuje wyłącznie jedno zadanie (`head_slow`).

**Kamera:** OV5640 z obiektywem 68 st po przekątnej, patrząca poziomo, do
znaczników AprilTag. Obraz z tego modułu jest lustrzany (stwierdzone na
klatce surowej), więc detektor odbija klatkę (`FLORA_HEAD_TAG_MIRROR`).

**Łącza UART:** w dół do bryły (UART1, 42/41) i w górę do tagcamu (UART2, 38/39).

### 3.3 Maszt: tagcam

Druga płytka Freenove ESP32-S3 WROVER CAM z kamerą OV5640 i obiektywem
160 st patrzącym w nadir. Brak czujników I2C, brak WiFi, jedno łącze UART
(115200) do głowicy. Mapa pinów: `components/flora_cam_board/include/flora_cam_board.h`.

**Kamera OV5640 - ustalenia sprzętowe:**

- moduł kamery grzeje się sam (czujnik pracuje z pełną szybkością niezależnie
  od liczby odbieranych klatek) - zegar XCLK obniżony z 20 do 10 MHz,
- moduł nie ma silniczka VCM, autofokusu nie ma; przy 160 st głębia
  ostrości wystarcza.

### 3.4 Płytki drukowane

Dwie płytki zaprojektowane w KiCad (`schemat/`):

- **płytka bryły** (`schemat/schemat.kicad_sch`, `.kicad_pcb`, gerbery):
  gniazdo ESP32-S3-DevKitC-1, przetwornice MP1584 i XL4015, INA226,
  klucze IRF4905 + 2N3904, gniazda MDD10A, silników, sonarów, czujnika
  gleby, DS18B20, poziomu wody, pompki, UART-u masztu, ładowarka CN3722,
- **płytka masztu** (`schemat/maszt_schemat/`): gniazdo ESP32-S3-CAM
  (także w wersji lustrzanej), ICM-20948, TCA9548A, BME280, złącza 5 x VEML7700.

Własne biblioteki footprintów: `doniczka.pretty` (DevKitC-1, MP1584),
`maszt.pretty` (ESP32-S3-CAM, ICM-20948 Adafruit, TCA9548A).

Wnioski do następnej wersji PCB głowicy (`docs/TODO.md`): wyprowadzić RST
multipleksera na wolny GPIO (dziś reset ESP nie resetuje muxa i zwarty
kanał kładzie całą magistralę) oraz złącza z zatrzaskiem zamiast goldpinów
(SCL leży obok GND - krzywa wtyczka to zwarcie).

---

## 4. Organizacja oprogramowania

### 4.1 Monorepo

```
components/        komponenty ESP-IDF wspólne dla wszystkich jednostek
hub/               firmware bryły (projekt ESP-IDF)
node/              firmware głowicy (projekt ESP-IDF)
tagcam/            firmware modułu kamery przeszkód (projekt ESP-IDF)
schemat/           KiCad: schematy, PCB, gerbery
ui/                panel WWW (React), apka na iPhone'a (Expo) i wspólny rdzeń TS
tools/
  dashboard/       mosquitto.conf - lokalny broker na Macu
  server/          konfiguracja serwera: Docker, Caddy, Mosquitto, CI
  telemetry/       Telegraf + InfluxDB + Grafana, eksport przejazdów
  rec/             nagrywanie przejazdów i wykresy
  vision/          prototypy i zbieranie danych wizyjnych (Python)
  host_tests.sh    wszystkie testy hostowe
testy/             zrzuty danych z testów na robocie (CSV)
.github/workflows/ CI: testy, budowanie firmware, wdrożenie serwera
```

Wspólne komponenty trafiają do każdego projektu przez `EXTRA_COMPONENT_DIRS`
w jego `CMakeLists.txt`. Dzięki monorepo kontrakt wiadomości
(`flora_msgs.h`) jest fizycznie jednym plikiem dla obu stron kabla.

**Środowisko:** ESP-IDF v6.1 (instalacja przez EIM), FreeRTOS, język C.
Skrypt `dev.sh` wciąga środowisko i wykrywa port (`./dev.sh hub fm` =
build + flash + monitor).

**Zależności z rejestru komponentów:** `espressif/esp32-camera`,
`espressif/mqtt` (od IDF 6.0 poza frameworkiem), `espressif/ds18b20`,
`espressif/onewire_bus`, port biblioteki AprilRobotics `apriltag`.

### 4.2 Warstwy

```
+-------------------------------------------------------------+
| APLIKACJA (hub/main, node/main, tagcam/main)                |
|  zadania FreeRTOS, spinanie modułów, MQTT, NVS, zegar       |
+-------------------------------------------------------------+
| LOGIKA - czysty C, bez ESP-IDF, testy hostowe               |
|  flora_nav (EKF, navcore, słońce)   flora_heading (HKF, mag)|
|  flora_guard  flora_pilot  flora_seek  flora_mission        |
|  flora_water  flora_energy  flora_pid  flora_ground         |
|  flora_spool (dziennik telemetrii offline)                  |
+-------------------------------------------------------------+
| STEROWNIKI I INFRASTRUKTURA (ESP-IDF)                       |
|  flora_motors flora_encoders flora_pump flora_sonar ...     |
|  flora_link flora_net flora_wifi flora_mqtt flora_ota       |
|  flora_diag flora_store flora_camera flora_tags             |
+-------------------------------------------------------------+
| ESP-IDF v6.1 + FreeRTOS + sterowniki sprzętowe (PCNT, LEDC, |
| RMT, I2C master, UART, ADC, esp_timer, esp_https_ota)       |
+-------------------------------------------------------------+
```

**Zasada czystego C:** komponenty warstwy logiki nie znają `esp_err_t`,
`ESP_LOG`, FreeRTOS ani zegara systemowego. Czas, stan sprzętu i wejścia
przychodzą w strukturach od wołającego, wyniki wychodzą jako struktury.
Pamięć dużych buforów podaje wołający (np. arena `flora_ground` z PSRAM).
Ten sam plik `.c` kompiluje się `gcc` na komputerze i `xtensa-gcc` na ESP.

### 4.3 Komponenty

**Sprzęt i sterowniki:**

| Komponent | Odpowiedzialność |
|---|---|
| `flora_board` | mapa pinów bryły, stałe mechaniczne, klucze NVS, wartości domyślne |
| `flora_head_board` | mapa pinów głowicy, stałe kamery AprilTag, adresy I2C, klucze NVS głowicy |
| `flora_cam_board` | mapa pinów tagcamu, wysokość obiektywu |
| `flora_motors` | napęd na MDD10A, strażnik utyku (bezruch i nadprąd), zatrzask |
| `flora_encoders` | enkodery x4 na PCNT z akumulacją przepełnień 16-bitowego licznika |
| `flora_pump` | pompka: dawki czasowe i objętościowe, ucinanie sprzętowym timerem, sufit czasu, praca na sucho |
| `flora_sonar` | JSN-SR04T, czas echa ze znacznika w ISR |
| `flora_soil` | ADC, kalibracja dwupunktowa, odmowa wyniku bez kalibracji |
| `flora_level` | XKC-Y25 z filtrem zgodnych odczytów (chlupanie wody) |
| `flora_temp` | DS18B20 przez RMT, tryb nieblokujący |
| `flora_ina226` | prąd i napięcie, współdzielona magistrala I2C |
| `flora_pwrsw` | klucz zasilania sekcji: wymuszona przerwa przed ponownym załączeniem, czas rozruchu, licznik czasu pracy |
| `flora_icm20948` | IMU 9-osiowe, tryb bypass dla AK09916, przemapowanie osi magnetometru |
| `flora_bme280` | BME280/BMP280 rozpoznawane po ID, tryb wymuszony (bez samonagrzewania) |
| `flora_veml7700` | VEML7700, callback przygotowania magistrali (mux) |
| `flora_i2cmux` | TCA9548A, wybór dokładnie jednego kanału |
| `flora_camera` | opakowanie `esp32-camera`: GRAY / RGB565 / JPEG, jeden format na uruchomienie |
| `flora_tags` | AprilTag: detekcja, odległość, azymut, jakość, ogniskowa z pomiaru |

**Komunikacja i infrastruktura:**

| Komponent | Odpowiedzialność |
|---|---|
| `flora_msgs` | kontrakt wiadomości UART (struktury, typy, rozmiary) |
| `flora_link` | transport ramek po UART: zadanie odbiorcze, ACK i ponawianie, wykrywanie życia, przekaźnik, liczniki |
| `flora_link_frame` | ramkowanie i parser; prawie czysty C, z ESP-IDF bierze tylko CRC z ROM (`esp_rom_crc.h`) |
| `flora_wifi` | stacja WiFi z ponawianiem wykładniczym z sufitem i losowym rozrzutem |
| `flora_mqtt` | klient ESP-MQTT, prefiks tematów, testament |
| `flora_net` | łańcuch prób: NVS -> serwer z firmware -> poprzednia sieć |
| `flora_ota` | aktualizacja z serwera: manifest, SHA-256, próba i powrót |
| `flora_diag` | logi W/E przez MQTT z buforem startu, informacja o starcie |
| `flora_store` | NVS: odczyt z domyślną bez zapisu, natychmiastowy commit, float jako u32 |
| `flora_spool` | bufor telemetrii na czas braku połączenia: dziennik rekordów we flashu (czysty C, test hostowy) |

**Logika (czysty C):**

| Komponent | Odpowiedzialność | Test hostowy |
|---|---|---|
| `flora_nav` | EKF pozycji, takt nawigacji z wariantami, pozycja słońca NOAA, bramki kompasu słonecznego, format nagrań | `host/test.c`, `host/replay.c`, `replay_test.sh` |
| `flora_heading` | filtr Kalmana kursu (HKF), kalibracja magnetometru, wykrywanie zakłóceń pola | `host/test.c` |
| `flora_pid` | PID z feedforwardem i anti-windup | `host/test.c` |
| `flora_guard` | strażnik napędu | `host/test.c` |
| `flora_pilot` | jazda do punktu, obrót, skan palików | `host/test.c`, `host/test_scan.c` |
| `flora_seek` | ucieczka z cienia | `host/test.c` |
| `flora_mission` | maszyna stanów doniczki | `host/test.c` |
| `flora_water` | polityka podlewania | `host/test.c` |
| `flora_energy` | polityka energii | `host/test.c` |
| `flora_ground` | wykrywanie wolnej przestrzeni z obrazu | `host/runner.c` (parzystość z Pythonem) |

---

## 5. Komunikacja między jednostkami

### 5.1 Warstwa łącza: `flora_link`

Generyczny transport ramek po UART. Zna tylko typ wiadomości (`uint8_t`)
i surowy bufor - znaczenie opisuje `flora_msgs`, dołączany przez aplikację.
Jeden komponent obsługuje wiele łącz naraz (głowica prowadzi dwa).

**Format ramki:**

```
+------+------+------+-------+------+------+-----------+--------+
| 0xA5 | ver  | type | flags | seq  | len  | payload   | crc16  |
|  1B  |  1B  |  1B  |  1B   |  1B  |  1B  | 0..64 B   |  2B BE |
+------+------+------+-------+------+------+-----------+--------+
         \_____________ CRC liczony od tąd _________/
```

- CRC-16/CCITT-FALSE (wielomian 0x1021, start 0xFFFF; wektor "123456789" -> 0x29B1),
- `ver` = wersja kontraktu; niezgodność zgłaszana callbackiem (prawie zawsze
  oznacza, że przeflashowano tylko jedną płytkę),
- parser waliduje długość względem typu (`flora_msgs_payload_size`), bo
  przekłamany bit długości często daje wartość mieszczącą się w zakresie,
- po błędzie parser przeszukuje odrzucony bufor od następnego bajtu, żeby
  nie zgubić prawdziwego 0xA5 w środku uszkodzonych danych (zakłócenia
  od silników potrafiłyby inaczej połknąć kolejną dobrą ramkę).

**Dwa poziomy niezawodności:**

- **telemetria** bez potwierdzeń - zgubiona ramka odtwarza się przy następnej,
  potwierdzanie 20 razy na sekundę to czysty narzut,
- **komendy** z numerem sekwencyjnym, ACK i ponawianiem (domyślnie 100 ms,
  3 próby), z tłumieniem duplikatów.

Dostarczanie jest "co najmniej raz" - stąd **wymóg idempotentności komend**:
tylko formy absolutne ("ustaw tempo 20"), nigdy przyrostowe ("zwiększ o 5").

**Wykrywanie życia:** brak ramek przez `peer_timeout_ms` (1 s) = łącze
zerwane. Brak osobnego heartbeatu - rolę tę pełni telemetria (np. tagcam
wysyła `CAM_STATUS` co 500 ms właśnie po to).

**Przekaźnik** (`flora_link_relay`): głowica przekazuje ramki tagcamu do
bryły bez pola adresu - typy wiadomości są globalnie unikalne, więc bryła
rozpoznaje nadawcę po typie. Przekazywane są tylko wiadomości bez ACK:
komenda z ACK potwierdzona przez pośrednika dawałaby nadawcy fałszywe
zapewnienie.

**Diagnostyka:** liczniki `frames_ok`, `err_crc`, `err_version`,
`err_length`, `uart_overflow`, `retransmits`, `cmd_timeouts`, `duplicates`
publikowane na `head/link`. Tryb pętli zwrotnej (`flora_link_set_loopback`)
pozwala przejść cały tor na jednej płytce bez kabla - to pierwszy test
rozruchowy głowicy.

**Prędkość:** domyślne 57600 bodów, celowo poniżej możliwości sprzętu.
Policzony ruch to ok. 391 B/s (7% łącza), a kabel biegnie w maszcie obok
przewodów silnikowych jako niesymetryczny UART 3,3 V - dłuższy bit to
większy margines na zakłócenia.

### 5.2 Kontrakt wiadomości: `flora_msgs`

Jeden plik nagłówkowy wspólny dla wszystkich jednostek. Zasady:

- **struktury `packed`, little-endian** (wszystkie końcówki to ESP32-S3,
  wystarcza `memcpy`),
- **bez float na kablu** - wartości stałoprzecinkowe z jednostką w nazwie
  pola (`heading_cdeg`, `temp_cc`, `field_h_cut`),
- **straże rozmiaru** `_Static_assert` dla każdej struktury - zmiana układu
  wywala kompilację zamiast dawać śmieci na kablu,
- **wersja kontraktu** podbijana przy każdej zmianie układu.

**Wiadomości:**

| Typ | Kierunek | Struktura | Rozmiar | Częstość | Treść |
|---|---|---|---|---|---|
| `ACK` 0x01 | obie | - | 0 | przy komendzie | potwierdzany numer w nagłówku |
| `PING`/`PONG` 0x02/0x03 | obie | `flora_pong_t` | 0/4 | na żądanie | uptime |
| `HELLO` 0x10 | głowica, tagcam -> bryła | `flora_hello_t` | 8 | po starcie | wersja kontraktu, mapa czujników |
| `ATTITUDE` 0x11 | głowica -> bryła | `flora_attitude_t` | 16 | 20 Hz | kurs, tempo kursu, pochylenie, przechył, jakość, flagi, sigma kursu |
| `SUN` 0x12 | głowica -> bryła | `flora_sun_t` | 18 | 1 Hz | azymut słońca względem głowicy, lux N/E/S/W (/4) |
| `WEATHER` 0x13 | głowica -> bryła | `flora_weather_t` | 16 | 0,1 Hz | ciśnienie, temperatura, wilgotność |
| `HEAD_STATUS` 0x14 | głowica -> bryła | `flora_head_status_t` | 8 | 0,2 Hz | czujniki odpowiadające, liczba błędów |
| `OBSTACLES` 0x15 | tagcam -> bryła (przez głowicę) | `flora_obstacles_t` | 24 | 4 Hz | 16 sektorów: 0 nie wiem, 1-253 cm, 254 wolne |
| `MAG_INFO` 0x16 | głowica -> bryła | `flora_mag_info_t` | 16 | 1 Hz | pole poziome, inklinacja, dryf żyro, flagi zakłóceń |
| `MAG_CAL_RESULT` 0x17 | głowica -> bryła | `flora_mag_cal_result_t` | 18 | po kalibracji | hard iron 3D, spłaszczenie elipsy, rozrzut |
| `LEVEL_CAL_RESULT` 0x18 | głowica -> bryła | `flora_level_cal_result_t` | 10 | po kalibracji | offset poziomu |
| `TAGS` 0x30 | głowica -> bryła | `flora_tags_t` | 40 | po detekcji | do 4 znaczników: id, odległość, azymut, jakość |
| `CAM_STATUS` 0x31 | tagcam -> bryła (przez głowicę) | `flora_cam_status_t` | 12 | 2 Hz | klatki, błędy, stan kamery |
| `CMD` 0x20 | bryła -> głowica | `flora_cmd_t` | 6 | rzadko, z ACK | kod komendy + argument |
| `TIME_SYNC` 0x21 | bryła -> głowica | `flora_time_sync_t` | 4 | co 10 s | zegar bryły |
| `WIFI` 0x22 | bryła -> głowica | `flora_wifi_msg_t` | 96 | po starcie i zmianie sieci, z ACK | sieć bryły; głowica przechodzi na nią, gdy ma inną |

**Komendy do głowicy (`flora_cmd_code_t`):** `REBOOT`, `SET_ATT_HZ`,
`CALIBRATE_GYRO` (głowica nieruchoma), `SET_SUN_GAIN`, `CALIBRATE_MAG`
(argument: czas zbierania 10-120 s), `CALIBRATE_LEVEL` (krok 0/1/2),
`SET_STILL` (robot stoi wg enkoderów, dla ZUPT; wysyłane przy zmianie
i co 1 s, nieważne po 2 s ciszy), `SET_CAMERAS` (maska kamer, które mają
pracować; przy zmianie i co 1 s, nieważna po 3 s ciszy; głowica przekazuje
ją tagcamowi).

**Znacznik czasu ATTITUDE** jest zdejmowany w chwili odczytu IMU, nie przy
wysyłaniu - filtr na dole potrzebuje wiedzieć, kiedy próbka powstała. Po
odebraniu `TIME_SYNC` głowica przelicza znaczniki na zegar bryły i ustawia
flagę `TIME_SYNCED`; bryła liczy wtedy wiek próbki wprost i kompensuje
opóźnienie kursu (`rate_z * wiek`).

**Flagi ATTITUDE:** `HEADING_VALID`, `MAG_VALID`, `SUN_FUSED`, `TILTED`
(przechył > 35 st), `MAG_DISTURBED`, `TIME_SYNCED`.

---

## 6. Firmware bryły (jednostka dolna)

### 6.1 Start i zadania

Kolejność startu (`hub/main/main.c`):

1. NVS (`flora_store_init`) - kalibracje, hasła, przełączniki,
2. diagnostyka (`hub_diag_init`) - od tej chwili ostrzeżenia czekają w kolejce na MQTT,
3. sprawdzenie wersji po OTA (`hub_ota_check_pending`),
4. przełączniki autonomii (`hub_autocfg_load`) - pętla napędu pyta o nie od pierwszego taktu,
5. INA226 (skan adresów 0x40-0x4F),
6. zadanie startowe: sieć, telemetria i sprzęt, łącza z głowicą,
   moduły autonomii, komendy MQTT.

Brak sieci nie blokuje reszty: klient MQTT ponawia w tle.

**Zadania i timery FreeRTOS bryły:**

| Zadanie | Priorytet | Okres | Moduł |
|---|---|---|---|
| `drive_pid` (esp_timer) | - | 20 ms | pętla prędkości kół, egzekucja strażnika |
| strażnik utyku (esp_timer) | - | 50 ms | `flora_motors` |
| `flora_link_rx` | 10 | zdarzenia UART | odbiór ramek z głowicy |
| `safety` | 6 | 50 ms | strażnik napędu |
| `nav` | 5 | 20 ms (50 Hz) | EKF pozycji, warianty |
| `pilot` | 5 | 50 ms | jazda do punktu, skan |
| `telemetry` | 4 | 100 ms (dzielniki per temat) | sprzęt i publikacja MQTT |
| `auto` | 4 | 1 s | energia -> podlewanie -> misja -> sen |
| `kal_glowicy` / `kal_jazda` | 4 | na czas kalibracji | kalibracje |
| `sonar` | 3 | cyklicznie | dalmierze |
| `rec` | 3 | 200 ms | nagrywanie przejazdu |
| `log_mqtt` | 2 | wg kolejki | logi na MQTT |
| `ota` | 3 | na czas aktualizacji | `flora_ota` |

Pętle krytyczne (napęd, strażnik utyku) chodzą na `esp_timer`, a nie
w zadaniach: zawieszone zadanie aplikacji nie zatrzyma kontroli silników.

### 6.2 Moduły aplikacji bryły (`hub/main/`)

| Moduł | Rola |
|---|---|
| `hub_telemetry` | inicjalizacja sprzętu bryły i publikacja jego stanu (płaski JSON z jednostkami w nazwach pól) |
| `hub_links` | łącze do głowicy, bufor ostatnich wiadomości każdego typu z czasem odbioru, `TIME_SYNC` co 10 s |
| `hub_drive` | pętla prędkości kół (PID), jedyne wejście do silników |
| `hub_nav` | EKF pozycji: zbiera wejścia, woła `flora_navcore_step`, publikuje warianty, zapamiętuje pozę |
| `hub_rec` | nagrywanie wejść nawigacji na `rec/data` |
| `hub_params` | geometria i miejsce pracy w NVS (rozstaw, koło, kamera, szerokość/długość, deklinacja) |
| `hub_headcal` | kalibracje głowicy wywoływane z bryły (magnetometr auto/manual, żyro, poziom), kalibracje jazdy (`track_cal`, `wheel_cal`) |
| `hub_sensorcal` | kalibracja wydajności pompki i bocznika INA226 |
| `hub_remote` | komendy `cmd/*` z MQTT |
| `hub_config` | ustawienia sieci i czujników zapisywane do NVS przez MQTT |
| `hub_autocfg` | przełączniki i progi autonomii w NVS, obszar roboczy |
| `hub_auto` | start modułów autonomii i wspólne zadanie 1 Hz |
| `hub_safety` | strażnik napędu na sprzęcie (wejścia -> `flora_guard` -> werdykt) |
| `hub_pilot` | jazda do punktu na robocie (`flora_pilot`, `flora_scan`) |
| `hub_water` | automatyczne podlewanie (`flora_water`) |
| `hub_mission` | szukanie słońca (`flora_mission` + `flora_seek`) |
| `hub_power` | polityka energii, klucz MDD10A, głęboki sen, klucz masztu |
| `hub_spool` | bufor telemetrii: partycja `spool`, odpływ offline z `flora_mqtt`, wysyłka zaległości na `buf/*` |
| `hub_diag` | logi i informacja o starcie |
| `hub_ota` | aktualizacja z serwera |
| `bringup_*` | testy rozruchowe sprzętu (napęd, zasilanie, czujniki, hydraulika, sieć), zaliczone i zostawione do ponownego użycia |

### 6.3 Napęd i regulacja prędkości

**Dwa tryby** (`drive_mode` w NVS):

- `pwm` - komenda zadaje surową moc (-100..100%) na koło,
- `pid` - komenda zadaje prędkość w mm/s, pętla co 20 ms wystawia moc.

**Regulator** (`flora_pid`):

```
u  = ff + P + I + D
ff = kff * v_zad + ks * sgn(v_zad)        feedforward + tarcie statyczne
P  = kp * e,  e = v_zad - v_pom
I  = suma(ki * e * dt), przycięta do +-i_max
D  = -kd * d(v_pom)/dt, filtrowane         z pomiaru, nie z uchybu
```

- feedforward robi większość pracy: prędkość silnika DC w stanie ustalonym
  jest w przybliżeniu proporcjonalna do napięcia, PID poprawia resztę,
- D z pomiaru: skok wartości zadanej nie daje "kopnięcia",
- całka przechowywana już pomnożona przez `ki`: zmiana `ki` w trakcie
  strojenia przez MQTT nie powoduje skoku wyjścia,
- anti-windup warunkowy: całka stoi tylko wtedy, gdy wyjście jest nasycone
  i znak uchybu pogłębiałby nasycenie; po zmianie znaku uchybu całkowanie
  rusza od razu, także przy nasyconym wyjściu,
- rampa zadanej (`pid_acc`, mm/s^2) i sufit prędkości (`pid_vmax`).

**Nastawy z testów (22.11.2026, plansza):** `kp 0,15`, `ki 0,4`, `kd 0`,
`kff 0,38`, `ks 3`, `pid_acc 300`, `pid_vmax 150`. Sam feedforward dawał
148 mm/s średnio przy zadanych 150 (różnica kół 9%), po dołożeniu PI
oba koła 152-153 mm/s po ok. 1 s, przeregulowanie 3-7%, jazda 13,5 i 50 mm/s
trzymana +-1 mm/s.

**Strażnik utyku** (`flora_motors`, poziom sterownika): utyk z bezruchu
(moc >= 15%, < 5 impulsów przez 400 ms) i z nadprądu (> 3 A szyny przez
300 ms) zatrzaskuje napęd do `cmd/stall_clear`.

**Dead-man:** ręczna jazda z panelu staje sama po 1,5 s bez odświeżenia
komendy (`DRIVE_HOLD_MS`), zadanie pilota ma termin ważności 300 ms.

**Jedno wąskie gardło:** każde żądanie mocy (ręczna jazda, kalibracje, pilot)
przechodzi przez `hub_drive_set_power` / `hub_drive_set_speed`, które pytają
strażnika (`hub_safety_permit`) o zgodę osobno na jazdę w przód, w tył
i obrót. Przy `guard_en = 0` strażnik zawsze się zgadza.

### 6.4 Odometria

Model napędu różnicowego, przyrosty dróg kół z enkoderów:

```
ds_L = dN_L * mm_per_count_L       ds_R = dN_R * mm_per_count_R
ds   = (ds_L + ds_R) / 2           dtheta = (ds_R - ds_L) / W
```

Średnica i różnica kół (`wheel_mm`, `wheel_ratio`) oraz rozstaw (`track_mm`)
są kalibrowane na robocie:

- `cmd/wheel_cal go` - robot jedzie 3 m prosto, użytkownik mierzy taśmą
  i podaje `cmd/wheel_cal <mm>`; z tego skale kół i ich stosunek,
- `cmd/track_cal` - 3 obroty w lewo i 3 w prawo, rozstaw z porównania
  obrotu kół z obrotem z żyroskopu głowicy.

Kolejność: koła -> rozstaw -> koła jeszcze raz (parametry są sprzężone).

---

## 7. Firmware głowicy masztu

### 7.1 Start i zadania

Kolejność startu (`node/main/main.c`):

1. NVS (offset żyroskopu, kalibracja magnetometru i poziomu),
2. sieć głowicy wcześnie (`head_net_early`) - logi czekają w kolejce na MQTT,
3. kontrola linii I2C przed startem sterownika (odblokowanie 9 impulsami
   SCL + STOP, gdy SDA wisi nisko),
4. test łącza w pętli zwrotnej, potem łącza docelowe (w dół i w górę),
5. test rozruchowy czujników (inicjalizuje je i zwraca uchwyty),
6. zadania robocze: fuzja 60 Hz, zadanie wolne 1 Hz,
7. kamera (tryb offline albo podgląd przez HTTP) i zadanie AprilTag.

Brak czujnika nie blokuje startu: fuzja czeka w stanie `INIT`, czujniki
wolne mają własne stany zdrowia i próbują ponownie co 10 s.

| Zadanie | Priorytet | Okres | Rola |
|---|---|---|---|
| `head_fusion` | 10 | 60 Hz | IMU, kurs, przechył, ATTITUDE co 3. takt (20 Hz), magnetometr 10 Hz, MAG_INFO 1 Hz |
| `head_slow` | 5 | 1 Hz | kompas słoneczny (4 x VEML przez mux), BME280, HEAD_STATUS |
| `znaczniki` | 4 (rdzeń 1) | ciągle | AprilTag |
| `head_net` | 4 | wg zdarzeń | WiFi, MQTT, komendy serwisowe, OTA |
| `flora_link_rx` x2 | 10 | zdarzenia UART | łącze w dół i w górę |

Częstotliwości są policzone: przy 100 kHz na I2C dają 9,1% obciążenia
magistrali, a błąd całkowania żyroskopu przy 60 Hz to 0,5 st na próbkę przy
obrocie 30 st/s.

**Komendy z bryły** (`head_cmd`): handler łącza NIE wykonuje komendy (blokowałby
odbiór kolejnych ramek, a kalibracja żyroskopu trwa 2 s). Ustawia flagę,
którą wykonuje zadanie będące właścicielem zasobu.

### 7.2 Maszyna stanów fuzji

```
INIT -> BIAS_LOAD -> (BIAS_CAL) -> ALIGN -> RUN
  ^                                          |
  +---------------- FAULT <-----------------+  (10 nieudanych odczytów IMU z rzędu)
```

- `BIAS_LOAD` - offset żyroskopu z NVS (głowica jest odcinana od zasilania
  przez bryłę, nie da się zagwarantować bezruchu przy każdym starcie),
- `BIAS_CAL` - pomiar offsetu (2 s, bezruch: |omega| < 2 st/s, |a| w 8% od 1 g),
- `ALIGN` - czeka na pierwszy odczyt magnetometru, żeby ustawić kurs,
- `RUN` - normalna praca.

### 7.3 Przechył i pochylenie

Filtr komplementarny (`TILT_TAU_S = 1 s`): żyroskop niesie szybkie zmiany,
akcelerometr koryguje wolno. Korekta z akcelerometru tylko wtedy, gdy
wypadkowa jest w 8% od 1 g (przy przyspieszeniach akcelerometr kłamie).
Offset poziomu (`level_cal`) oddziela przekrzywienie płytki od pochyłości
podłoża: pomiar w dwóch pozycjach robota obróconego o 180 st, średnia.
Kalibracja może być automatyczna (`cmd/level_cal auto` - robot sam się obraca).

### 7.4 Filtr Kalmana kursu (`flora_hkf`)

Stan dwuwymiarowy:

```
x = [psi, b_z]     psi - kurs kompasowy CW od północy magnetycznej [st]
                   b_z - resztkowy dryf żyroskopu osi pionowej [st/s]
```

- **predykcja:** `psi += (omega - b_z) * dt`, gdzie `omega` to tempo zmiany
  kursu (minus `gyro_z`, bo oś Z IMU jest w górę), szum `q_psi = 0,05 st^2/s`,
  błądzenie dryfu `q_bias = 1e-4`,
- **pomiar magnetometru** (10 Hz) z bramką chi^2 (6,63 = 99%): skok kursu
  niezgodny z żyroskopem (np. stalowy przedmiot obok trasy) jest odrzucany,
- **pomiar dryfu na postoju (ZUPT):** gdy bryła zgłasza postój (`SET_STILL`)
  i głowica też się nie obraca, średnie tempo kursu z 1 s to sam dryf -
  aktualizuje `b_z` wprost (sigma 0,05 st/s),
- **niepewność wysyłana w dół** (`heading_sigma_cdeg`) z podłogą 2 st:
  błędy magnetometru są skorelowane w czasie, sama macierz P zeszłaby do
  ułamka stopnia,
- sigma magnetometru 4 st, przy przechyle > 35 st albo wypadkowej odległej
  od 1 g - 8 st,
- bez magnetometru kurs jest względny (sigma 180 st), a od 22.11.2026 tempo
  kursu w ATTITUDE jest wysyłane już po odjęciu dryfu z filtra.

Względem wcześniejszego filtru komplementarnego: dryf estymowany na bieżąco
(głowica nagrzewa się na słońcu, offset płynie z temperaturą), znana
niepewność, bramka na zakłócenia.

**Zakotwiczenie kursu:** głowica, która wystartowała bez magnetometru, ma kurs
względny i magnetometr nie przestawia go do końca sesji - zakotwiczenie daje
dopiero kalibracja. Wprowadzone po incydencie z 22.11.2026: pierwszy odczyt,
który przypadkiem przeszedł sprawdzenie pola, przestawił kurs o 154 st.
Trwała niezgodność filtra z magnetometrem przy polu w normie przez 30 s
(`MAG_RESYNC_MS`) przestawia kurs na magnetometr - na wypadek, gdyby filtr
zbiegł do złej wartości.

### 7.5 Kalibracja magnetometru (`flora_magcal`)

**Źródła błędów** (przyklejone do płytki głowicy):

- **hard iron** - stałe przesunięcie: własne zero AK09916 (nota ICM-20948,
  tabela 3: do +-2000 LSB = +-300 uT na oś; zmierzony egzemplarz ok. -40 uT
  w osi Z) plus namagnesowane części w pobliżu,
- **soft iron** - żelazo "zaginające" pole, spłaszcza okrąg w elipsę.

**Model:**

```
m'   = m - o                       o = (ox, oy, oz), hard iron w osiach płytki
L    = poziomowanie(m', przechył)  surowy przechył płytki względem grawitacji
c    = W * (Lx, Ly)                soft iron w poziomie, macierz 2x2 symetryczna
kurs = atan2(cy, cx)               kompasowy, CW
```

**Skąd `oz`:** robot obraca się tylko wokół pionu, więc `oz` i pionowa
składowa pola Ziemi są z ruchu nierozróżnialne. Rozdziela je znana
inklinacja miejsca pracy (`FLORA_HEAD_MAG_INCL_DEG`, Kraków 66,5 st):
pionowa ziemska = pozioma * tan(inklinacji), reszta to `oz`. Inklinację
trzeba znać z dokładnością 0,5 st (1 st błędu to ok. 2 st kursu na 10 st
pochyłości).

**Dopasowanie:** iteracyjnie poziomowanie z bieżącym `o` -> elipsa metodą
najmniejszych kwadratów (stożkowa `Ax^2 + Bxy + Cy^2 + Dx + Ey = 1`, układ
5x5 w double na danych znormalizowanych) -> poprawka `o`. Do 1200 próbek,
12 sektorów po 30 st. Wynik: status, pokryte sektory, spłaszczenie osi,
rozrzut promienia po korekcji.

**Dlaczego 3D:** poprzedni model (2D na surowych x, y) przy płytce
przechylonej w czasie kalibracji zapamiętywał przeciek pionowego pola jako
hard iron. Przy 40 uT * sin(10 st) = 7 uT daje to ok. 20 st błędu kursu
na skarpie. W symulacji (płytka 5,7 st, hard iron (12, -7, -40)) nowy model
odzyskuje przesunięcie co do 0,05 uT, a kurs na pochyłości 10 st ma błąd
0,1 st (stary: 21 st).

**Przebieg:** `cmd/mag_cal auto` - bryła sama obraca robota w miejscu
(ok. 20 st/s) przez zadany czas; `manual` - głowicę obraca się ręcznie.
Wynik na `head/mag_cal`. Kalibracja z 22.11.2026: 400 próbek, 12/12
sektorów, osie 1,07, rozrzut 3,8%, hard iron (-15,6; 14,9; -40,3) uT,
pole poziome 19,9 uT, inklinacja -66,6 st.

### 7.6 Wykrywanie zakłóceń pola (`flora_magdist`)

Kalibracja usuwa zniekształcenia stałe. Zmienne (stal obok trasy, kabel,
prąd silników) wykrywane są na bieżąco trzema niezależnymi objawami:

1. pole poziome różni się od kalibracyjnego o > 15%,
2. inklinacja różni się o > 8 st,
3. filtr kursu odrzuca magnetometr dłużej niż 2 s (pole obrócone, ale
   o normalnej wartości).

Histereza: powrót do "czysto" po 2 s bez objawów. W czasie zakłócenia kurs
niesie sam żyroskop, a ATTITUDE ma flagę `MAG_DISTURBED`.

### 7.7 Kompas słoneczny

Cztery VEML7700 w krzyżu z przegrodami, patrzące w N, E, S, W względem
głowicy. Najmniejsze wzmocnienie i najkrótszy czas całkowania (1/8, 25 ms),
bo pełne słońce to ponad 100 000 lx.

**Azymut** (`head_sun_azimuth`): ważona suma wektorowa kierunków kanałów,
po odjęciu najmniejszego kanału (światło rozproszone pada na wszystkie
cztery równo i rozmywa wynik). Kontrast `(max - min) / max` poniżej progu =
pełne zachmurzenie, kierunku nie ma.

**Dokładność:** wskazuje stronę, z której świeci słońce, a nie kurs. W pełnym
słońcu zwykle tylko jeden czujnik widzi je wprost (F-01, 31.12.2026).

Kurs ze słońca liczy dopiero bryła (rozdział 9.5), bo potrzebuje czasu UTC
i pozycji słońca z algorytmu NOAA.

### 7.8 Znaczniki AprilTag (`head_tags`, `flora_tags`)

- rodzina **tag36h11**, kamera 68 st, 320x240, decymacja 1,0 (pełna
  rozdzielczość, maksymalny zasięg kosztem tempa: 0,3-0,5 kl/s),
- klatka RGB565 zamieniana na szarość (z odbiciem lustrzanym) w zadaniu,
- **ogniskowa** 320 px, zmierzona 25.12.2026 taśmą i przejazdem (z katalogowego kąta 56,7 st wychodzi 297);
  uściślana pomiarem znacznika na znanej odległości,
- **rozmiar znacznika** 300 mm (zasięg `320 * 300 / 8 = 12 m`,
  bo dekodowanie 36h11 wymaga ok. 8 px na bok); wydruk: `znaczniki/generuj.py`,
- **azymut:** `beta = atan((u_c - w/2) / f)`, rozdzielczość 0,19 st na całym zasięgu,
- **odległość:** głębokość z pozornego rozmiaru (podobieństwo trójkątów),
  podzielona przez `cos(beta)`,
- **jakość:** minimum z dwóch czynników - ostrości krawędzi (`decision_margin * 1,5`)
  i pozornego rozmiaru (pełne zaufanie od 40 px boku); detekcje z małym
  `decision_margin` są odrzucane, bo fałszywa detekcja szkodzi filtrowi
  bardziej niż brak detekcji.

**Asymetria dokładności:** błąd 1 px w boku daje błąd odległości rosnący
z kwadratem (1 m: 11 mm, 3 m: 98 mm, 6 m: 379 mm, 11 m: 1209 mm), a azymut
zostaje dokładny. Filtr ma ufać kierunkowi bardziej niż odległości.

**Pamięć:** AprilTag zjadał wewnętrzny RAM głowicy (wolne 6 kB, padało TLS
i MQTT). TLS i zwykłe `malloc` przeniesione do PSRAM (`node/sdkconfig.defaults`):
wolne 153 kB, minimum 78 kB.

### 7.9 Sieć głowicy

Głowica ma własne WiFi i połączenie z brokerem (`head_net.c`), niezależne
od UART-u w maszcie - da się ją debugować bez kabla i wtedy, gdy łącze
z bryłą nie działa. Tematy: `headstatus` (online/offline z testamentem),
`head/log`, `head/boot`, `head/ota`, komendy `headcmd/<x>` z odpowiedzią
na `headack/<x>` (`log`, `reboot`, `ota`, `config/<klucz>`).

Wyłącznik: `FLORA_HEAD_NET_DEFAULT`. Podgląd kamery przez HTTP (MJPEG,
`/stream`, `/jpg`, `/raw`) to osobna flaga serwisowa `FLORA_HEAD_CAM_NET_DEFAULT`:
domyślnie wyłączona, bo serwer HTTP walczy z wizją o kamerę (czas na klatkę
skakał z 233 ms na 1728 ms), radio to największy pobór, a linker wyrzuca
wtedy stos sieciowy (obraz 398 kB zamiast 1034 kB).

---

## 8. Moduł kamery przeszkód (tagcam)

### 8.1 Firmware

`tagcam/main/main.c`: dwa zadania - `przeszkody` (4 Hz, priorytet 4, rdzeń 1,
tylko gdy bryła chce kamery przeszkód - inaczej kamera jest
deinicjalizowana) i `status` (CAM_STATUS co 500 ms, także gdy kamera nie
wstała albo śpi, bo to on utrzymuje łącze przy życiu). Gdy kamera jest
niepotrzebna, procesor jest w lekkim śnie: budzi go bajt od głowicy albo
zegar co 0,7 s (sam CAM_STATUS). Nie śpi przez 15 s po starcie i przy
komputerze podłączonym do USB. Po nawiązaniu łącza wysyła `HELLO`. Kamera
w RGB565 320x240, XCLK 10 MHz (przy niepowodzeniu próba z 20 MHz). Arena
detektora w PSRAM.

### 8.2 Algorytm wykrywania wolnej przestrzeni (`flora_ground`)

**Zasada:** nie uczymy się, jak wygląda przeszkoda. W każdej klatce od nowa
uczymy się, jak wygląda PODŁOŻE tuż przy robocie, i szukamy miejsc, gdzie
przestaje tak wyglądać. Dlatego to samo działa na kostce, betonie, tarasie
i trawie bez żadnego uczenia.

**Barwa, nie jasność:** na jednolitym betonie cień ma większy kontrast niż
prawdziwa przeszkoda. Chromatyczność znormalizowana (udział kanału w sumie
kanałów) jest z definicji odporna na jasność - zacieniony beton zostaje betonem.

**Siatka polarna:** kamera patrzy prosto w dół, więc obraz to widok z góry
na koło podłoża wokół robota, a odległość od środka kadru jest odległością
od robota. Kadr cięty jak tarcza: **12 pierścieni** (odległość) x
**16 wycinków** (kierunek, od lewej do prawej) w wachlarzu 160 st,
promień wewnętrzny 40 px (obrys bryły), zewnętrzny 150 px (dalej dystorsja
160 st zabija rozdzielczość).

**Potok na klatkę:**

1. przypisanie pikseli do komórek z tablicy liczonej raz przy inicjalizacji
   (w pętli nie ma funkcji trygonometrycznych),
2. średnia z bloków 4 x 4 px (szum przy słabym świetle), potem dla każdej
   komórki histogram chromatyczności 12 x 12 kubełków; bloki
   za ciemne (suma kanałów < 90) i prześwietlone (kanał > 246) odrzucane,
3. **wzorzec podłoża** z pierścieni najbliżej robota: zbiór kubełków
   pokrywający 85% pikseli pierścienia (`ring_cover`); reszta rozkładu
   barw to przeszkoda,
4. **wzorzec dla wycinka liczony z POZOSTAŁYCH PIĘTNASTU** - inaczej
   przeszkoda wchodzi do wzorca, według którego jest oceniana, i uznaje sama
   siebie za podłoże,
5. komórka, w której mniej niż 70% pikseli (`thr`) pasuje do wzorca, to
   przeszkoda; komórka bez wiarygodnych pikseli - "nie wiem",
6. pamięć 3 ostatnich wzorców (płynna zmiana powierzchni); komórki o barwie
   dalekiej od mediany nie wchodzą do wzorca, bo inaczej przeszkoda tuż przy
   robocie zostaje zapamiętana jako podłoga,
   - przeszkodą jest też komórka o barwie bardzo dalekiej od podłogi pod
     robotem (o ile nie jest jaśniejsza: odblask) oraz komórka ciemniejsza
     i innej barwy niż podłoga po obu jej stronach,
7. pierwszy pierścień z przeszkodą w wycinku zamieniany na odległość
   z geometrii nadiru obiektywu równoodległościowego:

```
rho = h * tan(r / f),      f = ok. 143 px/rad (160 st po przekątnej, 320x240)
```

Wynik: 16 wartości w cm (0 nie wiem, 254 wolne), wprost do `flora_obstacles_t`.
Bez zmierzonej wysokości obiektywu `h` (`FLORA_CAM_HEIGHT_MM = 0`) każdy
sektor idzie jako "nie wiem", co dla strażnika znaczy "nie jedź" - stan bezpieczny.

**Dobór progu `ring_cover`** (zbiór z 1-2.11.2026): 0,90 - zero fałszywek
na 12 klatkach czystej podłogi, ale szeroka przeszkoda znika; 0,85 - obie
syntetyczne przeszkody wykryte, jedna fałszywka na 12; 0,75 - dwie fałszywki.
Wybrano 0,85: budżet przegapionej przeszkody 2%, fałszywego zatrzymania 10%.

**Wydajność:** ok. 233 ms na klatkę, prawie w całości czekanie na czujnik
(XCLK 10 MHz -> PCLK 4 MHz, ok. 4,3 kl/s), nie obliczenia.

**Znane granice metody:** przeszkoda wypełniająca ponad ok. 15% pierścienia
(szersza niż ok. 3 wycinki) może się ukryć, bo wchodzi do wzorca przez
sąsiednie wycinki; silny odblask na gładkiej powierzchni jest uznawany za
tę powierzchnię; wszystkie dotychczasowe sesje były nocne (najtrudniejsze
warunki dla metody opartej na barwie).

**Weryfikacja portu:** prototyp w Pythonie (`tools/vision/ground.py`)
i wersja C (`components/flora_ground/host/runner.c`, ten sam plik `.c`
skompilowany `gcc`) dają identyczny wynik: 66 klatek na 66 (24.12.2026). Harness nie
wykrywa problemów z pamięcią - tak przeszło przepełnienie stosu (histogramy
pierścieni 9 kB przy stosie zadania 4 kB), które na ESP wywalało zadanie
po 2 s; bufory robocze są dlatego w arenie, nie na stosie.

---

## 9. Nawigacja: estymacja pozycji

### 9.1 Układy współrzędnych i konwencje

- **robot:** +X do przodu (strona masztu), +Y w lewo, kąt dodatni CCW,
- **mapa:** (0, 0) to środek osi kół w chwili `pose_reset`; mapę wyznaczają
  paliki ze znacznikami, nie północ,
- **kursy z głowicy i kompasu słonecznego są KOMPASOWE:** CW od północy.
  Obrót robota CCW o d zmniejsza kurs o d.

### 9.2 Rozszerzony filtr Kalmana (`flora_ekf`)

**Stan:**

```
x = [x, y, theta, b]
  x, y   [mm]   pozycja w mapie
  theta  [rad]  kąt osi +X robota, CCW od osi X mapy
  b      [rad]  kurs kompasowy osi X mapy
```

`b` zbiera wszystko, co różni kurs z głowicy od kąta w mapie: północ
magnetyczną, montaż głowicy na maszcie i obrót mapy względem północy.
Bez znaczników `b` stoi w miejscu i niczego nie psuje, znaczniki je dostrajają.
Na starcie `b` nieznane (sigma = pi), pierwszy pomiar kursu ustawia je w całości.

**Predykcja z odometrii** (`predict_odom`, co 20 ms):

```
ds = (ds_L + ds_R) / 2,   dth = (ds_R - ds_L) / W,   m = theta + dth/2
x     += ds * cos(m)
y     += ds * sin(m)
theta += dth
```

Szum na koło proporcjonalny do drogi: `sigma^2 = k * |ds|` (`k_wheel = 0,5 mm^2/mm`).
Poślizg w skrętach wychodzi z tego sam: koła jadą w przeciwne strony i duży
rozjazd daje duży przyrost niepewności theta. `b` błądzi losowo (`q_b`).

**Predykcja z żyroskopem** (`predict_odom_gyro`, wariant `gyro_tags`): droga
z kół, obrót z żyroskopu głowicy. Lekki poślizg psuje przede wszystkim kąt
z różnicy kół, a błąd kąta rośnie z każdym metrem; żyroskop nie ma poślizgu,
jego słabością jest dryf (wariancja `gyro_q = 4,6e-5 rad^2/s`, ok. 3 st/min,
plus błąd skali 1%).

**Predykcja statyczna** (`predict_static`, wariant `no_odom`): poza stoi,
niepewność rośnie z czasem - do porównania, ile wnosi odometria.

**Ocena odometrii żyroskopem** (`observe_gyro`): nie poprawia theta, ale gdy
suma (obrót kół - obrót żyroskopu) od ostatniego przyjętego kursu wyjdzie
poza martwą strefę (0,035 rad), P theta rośnie o kwadrat nadwyżki ponad
tę strefę (dokładany przyrostowo, więc łącznie od ostatniego kursu
dodane jest dokładnie nadwyżka^2, a nie suma po krokach). Błąd
systematyczny dostaje realną niepewność i najbliższy pomiar kursu
przechodzi bramkę od razu.

**Pomiar kursu** (1D, głowica albo słońce):

```
h(x) = b - theta  (mod 2 pi)
```

**Pomiar znacznika** (2D, znany palik `(tx, ty)`, kamera w `(cx_r, cy_r)` w układzie robota):

```
c  = (x, y) + R(theta) * (cx_r, cy_r)        położenie kamery w mapie
d  = |(tx, ty) - c|                          odległość
be = atan2(ty - c_y, tx - c_x) - theta       kąt od osi +X robota, CCW
```

Odległość z kamery jest ukośna; przy różnicy wysokości kamery i znacznika
`dh` bryła bierze `sqrt(d^2 - dh^2)` (`cam_h_mm`, `tag_h_mm`).

**Bramka Mahalanobisa** dla każdej aktualizacji: chi^2 6,63 (1D) i 9,21 (2D),
czyli 99%. Pomiar zbyt daleki od przewidywania jest odrzucany i liczony.

**Przeskok kompasu** (`flora_ekf_doubt_heading`): gdy kurs głowicy zmieni się bez
obrotu w żyroskopie, kurs robota zostaje, ale theta i b stają się wspólnie
niepewne o wielkość przeskoku, a pozycja o przeskok razy odległość od ostatniego
palika. Rozstrzygają paliki: jeden nie odróżnia błędu kursu od przesunięcia w bok,
dwa różne już tak. Przejazd z 25.12.2026: błąd ok. 52 cm -> 6 cm.

**Wyjście z blokady palików:** po 3 zgodnych ze sobą odrzuceniach tego samego
palika z rzędu (ok. 7 s postoju) rośnie niepewność x, y i pozycja wraca na palik.
Odczyty różne od siebie dalej odpadają, a przyjęty inny palik zeruje licznik
(wtedy błędne jest położenie w mapie). Nagranie 25.12.2026: koła zgubiły 32 cm,
filtr odrzucił 65 dobrych odczytów z rzędu.

**Wyjście z blokady bramki kursu:** po 10 odrzuceniach kursu z rzędu pomiar
jest przyjmowany po powiększeniu niepewności o kwadrat innowacji. KTÓREJ
niepewności - rozstrzyga żyroskop:

- żyroskop działa (obserwacja w ostatnich ok. 2 s): obrót robota jest
  potwierdzony przez koła i żyroskop, więc uparcie inny kurs bezwzględny
  znaczy, że przesunęło się ODNIESIENIE (magnetometr) - rośnie niepewność
  `b`, theta i pozycja zostają,
- bez żyroskopu: rośnie theta (koła mogły się ślizgać).

Wprowadzone po incydencie z 22.11.2026 (przejazd 1): skok kursu głowicy
o 154 st bez obrotu w żyroskopie, bryła po 10 odrzuceniach przyjęła go
siłą do theta i pełny filtr odjechał o metr. Po poprawce skok przeszedł do `b`,
poza bez zmian (sprawdzone na żywo).

### 9.3 Takt nawigacji i warianty (`flora_navcore`)

Logika jednego taktu (50 Hz) wydzielona z `hub_nav.c` do czystego C, żeby
ten sam kod liczył na robocie i na komputerze nad nagraniem.

**Siedem wariantów filtru liczonych równolegle na tych samych danych:**

| Wariant | Źródła | Temat MQTT |
|---|---|---|
| `full` (główny) | droga z kół, obrót z żyroskopu, kurs głowicy, znaczniki | `tele/pose` |
| `odom` | sama odometria | `tele/pose_odom` |
| `head` | odometria + kurs głowicy | `tele/pose_head` |
| `head_sun` | odometria + kurs głowicy + słońce | `tele/pose_head_sun` |
| `odom_tags` | odometria + znaczniki | `tele/pose_odom_tags` |
| `no_odom` | kurs głowicy + słońce + znaczniki (model statyczny) | `tele/pose_no_odom` |
| `gyro_tags` | droga z kół, obrót z żyroskopu + znaczniki | `tele/pose_gyro_tags` |

Jeden przejazd daje wszystkie kombinacje na identycznej trajektorii -
różnice wynikają wyłącznie z fuzji, nie z innego poślizgu w kolejnym
przejeździe. To główne narzędzie oceny w pracy.

**Reguły taktu:**

- kurs z głowicy do EKF najwyżej co 0,5 s - to wyjście filtru Kalmana
  głowicy, kolejne próbki są skorelowane; podłoga niepewności 40 st (błąd pola trwa kilkanaście s, a pomiar jest co 0,5 s; do 25.12.2026 było 4 st),
- kompensacja opóźnienia: kurs przesuwany o `rate_z * wiek`, gdy głowica
  ma `TIME_SYNC`,
- **skok kursu głowicy** > 20 st między kolejnymi ATTITUDE, którego nie
  widać w żyroskopie, przesuwa tylko `b` we wszystkich wariantach z kursem
  głowicy (przestawienie odniesienia, nie obrót robota),
- **znaczniki tylko na postoju** (postój = < 1 mm drogi w oknie 0,5 s):
  kamera ma 0,3-0,5 kl/s, w ruchu pomiar byłby opóźniony o kilka cm.
  Liczy się chwila WYKONANIA klatki, nie odbioru: głowica podaje ją
  w zegarze bryły (`FLORA_TAGS_TIME_SYNCED`), a filtr bierze tylko klatki
  zrobione po uznaniu postoju. Klatka z obrotu, która dotarła na postoju,
  jest odrzucana (`n_dets_moving`). Bez czasu klatki postój musi trwać
  `tag_latency_s` (4 s),
- słońce do EKF najwyżej raz na 5 s, po bramkach (9.5),
- skok licznika enkodera > 100 mm w takcie - takt pomijany (`n_jumps`).

### 9.4 Zapamiętywanie pozy

Na postoju (3 s bez ruchu, najwyżej co 30 s, po przesunięciu o 5 cm albo
3 st) poza głównego wariantu idzie do NVS. Po restarcie, OTA albo
wybudzeniu z głębokiego snu wraca do wszystkich wariantów razem z `b`,
z niepewnością 30 cm i 10 st (robot mógł zostać przeniesiony). Przeniesiony
robot: `cmd/pose_reset "x y th"`.

### 9.5 Kompas słoneczny w EKF (`flora_sun`, `flora_sungate`)

Tylko w wariantach porównawczych `head_sun` i `no_odom`. Głównej pozycji
(`full`) nie poprawia, bo krzyż jest na to za mało dokładny (F-01).

**Pozycja słońca:** algorytm NOAA (wzory z arkusza NOAA Solar Calculator),
ok. 0,01 st w latach 1800-2100, liczony w double (dzień juliański ma ok.
7 cyfr przed przecinkiem, float zgubiłby minuty). Kurs geograficzny
głowicy:

```
kurs_geo = azymut_NOAA - azymut_zmierzony;   kurs_mag = kurs_geo - deklinacja
```

**Bramki** - zły kurs ze słońca (lampa, odbicie od szyby, słońce nisko)
jest groźniejszy niż brak kursu, więc pomiar przechodzi kolejno:

1. **światło:** najjaśniejszy kanał >= 15 000 lx (słońce bezpośrednie
   30-100 tys. lx, wnętrze ok. 0,3-1 tys.),
2. **niebo:** znany czas UTC i słońce > 10 st nad horyzontem,
3. **stałość:** 3 ostatnie pomiary dają ten sam kurs osi mapy (psi + theta)
   w granicach 10 st - ta wielkość nie zależy od obrotu robota, a odbicia skaczą,
4. **zgodność z magnetometrem:** |psi_słońce - psi_głowica| <= 20 st, gdy
   głowica ma świeży kurs z magnetometrem.

Przyjęty pomiar dostaje sigma 15 st (głowica 40 st, ale 10 x częściej); do 25.12.2026 waga
magnetometru w EKF jest kilkanaście razy większa - słońce dostraja, nie
przełamuje. Bez magnetometru słońce jest jedynym kursem bezwzględnym:
bramka 4 odpada, sigma 20 st. Wynik bramki na `tele/nav_sun` (pole `gate`).

### 9.6 Nagrywanie i odtwarzanie przejazdów

`cmd/rec on`: w każdym takcie `hub_nav` zapisuje dokładnie wejścia
`flora_navcore_step`, rekorder co 200 ms wysyła paczkę na `rec/data`
(ok. 2 kB/s). Format tekstowy (`flora_navlog.h`):

```
V,<wersja>                                       nagłówek
P,<mm_l>,<mm_r>,<track>,<cam_x>,<cam_y>,<lat>,<lon>,<decl>   parametry
C / M,<id>,<x>,<y>                               mapa palików
R,<x>,<y>,<th>                                   pose_reset
A,<age_us>,<kurs_cdeg>,<tempo_cdps>,<flagi>,<sigma>,<q>      ATTITUDE
S,<unix_s>,<azymut>,<lux N>,<lux E>,<lux S>,<lux W>,<valid>  słońce
G,<wiek_us>,<n>[,<id>,<odl>,<azymut>,<q>]*n      znaczniki; wiek klatki względem E, -1 nieznany (wersja 1: bez wieku)
E,<t_us>,<zliczenia L>,<zliczenia P>             enkodery, zamyka takt
```

Liczby całkowite tam, gdzie robot ma całkowite, żeby odtworzenie było
bit w bit. Każda wiadomość MQTT zaczyna się `#<numer>` - luka to zgubiona
wiadomość (licznik `drops` na `tele/rec`).

Na komputerze `components/flora_nav/host/replay.c` liczy nagranie tym samym
kodem: bez zmian wychodzi to samo co na robocie (weryfikacja zgodności
kodu robota i komputera), ze zmienionym strojeniem (`--head-floor`,
`--deadband`, `--k-wheel`) albo kalibracją widać, co by było na tym samym
przejeździe. `--end "x y"` liczy błąd zamknięcia każdego wariantu,
`--csv` + `tools/rec/plot.py` rysuje trajektorie z pozycjami znaczników.

---

## 10. Funkcje autonomiczne

### 10.1 Zasady

- **docelowo wszystkie funkcje są włączone** - robot ma działać sam, bez
  udziału człowieka,
- **na etapie testów są wyłączone** i włączane pojedynczo - każda funkcja ma
  przełącznik w NVS (`guard_en`, `pilot_en`, `water_en`, `mission_en`,
  `sleep_en`, `mdd_key_en`); przy wszystkich na 0 robot zachowuje się jak
  bez nich, więc każdą funkcję można sprawdzić osobno, zanim zacznie
  współpracować z pozostałymi,
- włączane pojedynczo przez `cmd/config/<klucz>`, bez flashowania,
  działają od razu, stan na `config_auto`,
- logika w czystym C z testem hostowym, na robocie tylko klej (`hub_*`),
- progi w NVS (`hub/main/hub_autocfg.h`).

| Przełącznik | Funkcja | Logika | Na robocie | Stan |
|---|---|---|---|---|
| `guard_en` | strażnik napędu | `flora_guard` | `hub_safety` | `tele/safety` |
| `pilot_en` | jazda do punktu, obrót, skan | `flora_pilot`, `flora_scan` | `hub_pilot` | `tele/pilot` |
| `water_en` | podlewanie | `flora_water` | `hub_water` | `tele/water` |
| `mission_en` | szukanie słońca | `flora_seek`, `flora_mission` | `hub_mission` | `tele/mission` |
| `sleep_en` | głęboki sen, wyłączanie masztu | `flora_energy` | `hub_power` | `tele/energy` |
| `mdd_key_en` | klucz 12 V sterownika MDD10A | - | `hub_power` | - |

**Hierarchia sterowania:**

```
  hub_mission (1 Hz) --goto(x,y)--> hub_pilot (20 Hz) --v_L, v_R--> hub_drive (50 Hz) --> silniki
        ^                                ^                               ^
   hub_water, hub_power             poza z hub_nav                 hub_safety (20 Hz)
   (zgody: jazda, podlewanie, sen)                                 werdykt: przód/tył/obrót
```

Wspólne zadanie 1 Hz (`hub_auto`) liczy w ustalonej kolejności: energia ->
podlewanie -> misja -> decyzja o śnie (w kolejnym kroku widzi już świeże zgody).

### 10.2 Strażnik napędu (`flora_guard`, `hub_safety`)

Z czujników robi zgodę na jazdę osobno **w przód, w tył i na obrót** plus
limit mocy. Nie dotyka silników - werdykt egzekwuje wyłącznie `hub_drive`.

| Straż (bit `guard_mask`) | Działanie | Domyślnie |
|---|---|---|
| CAM (1) | przeszkoda w korytarzu jazdy (pół-szerokość 290 mm) bliżej niż próg blokuje jazdę w przód; sektor "nie wiem" w stożku 30 st na wprost = zajęty; brak świeżej ramki (> 1 s) = zajęte; blokują dopiero 2 z 3 ostatnich ramek | stop 350 mm |
| SONAR (2) | dwa przednie blokują jazdę w przód, tylny w tył; brak echa NIE blokuje (dalmierz nie odróżnia "pusto" od "odpięty"); liczy się drugie najbliższe echo z 5 pomiarów | przód 350 mm, tył 300 mm |
| TILT (4) | przechył lub pochylenie ponad próg zatrzymuje wszystko (maszt podnosi środek ciężkości) | stop 20 st, zwolnienie 15 st |
| VOLTAGE (8) | napięcie szyny poniżej progu przez 2 s zatrzymuje jazdę, zanim BMS odetnie resztę | stop 11,8 V, zwolnienie 12,2 V |
| STALE (16) | ATTITUDE starsze niż 500 ms: autonomia stoi, ręczna jazda z limitem 30% | - |

- obrót w miejscu blokują tylko TILT i VOLTAGE - przeszkoda z przodu ma
  pozwolić się odwrócić i odjechać,
- zdjęcie blokady wymaga 500 ms nieprzerwanego spokoju (bez szarpania
  start/stop na granicy progu),
- **zawieszony strażnik = STOP:** werdykt starszy niż 300 ms przy włączonym
  strażniku oznacza brak zgody,
- zadanie co 50 ms, pętla napędu co 20 ms tylko pyta o werdykt,
- `tele/safety` z polem `reasons` (suma bitów aktywnych powodów).

### 10.3 Jazda do punktu (`flora_pilot`, `hub_pilot`)

Wejście: poza z EKF. Wyjście: zadane prędkości kół w mm/s dla pętli PID.

Cel spoza obszaru roboczego pomniejszonego o margines jest odrzucany
(`ESP_ERR_NOT_ALLOWED`, opis obszaru w 10.5). Prostokąt jest wypukły, więc
sprawdzenie samego celu wystarcza: prosta jazda od punktu w środku do celu
w środku cała zostaje w środku. Robot stojący poza obszarem może do niego
wrócić.

```
IDLE -> TURN <-> DRIVE -> FINAL -> DONE
                   |
                   +--> FAILED (no_progress / timeout / cancelled / blocked / safety)
```

- **TURN:** błąd kursu > 25 st - stoi i obraca się, aż spadnie poniżej 6 st (histereza),
- **DRIVE:** jazda z prędkością malejącą w promieniu 300 mm od celu
  (`v_max` 120, `v_min` 40 mm/s), poprawka kursu proporcjonalna (`k_heading` 1,5),
- **FINAL:** opcjonalny obrót do zadanego kursu końcowego,
- **koniec bez celu:** brak postępu 30 mm przez 8 s (poślizg, pod górkę,
  strażnik przy wyłączonym wymijaniu), przekroczone 180 s albo wyczerpane
  objazdy (`blocked`). Decyzja, co dalej, należy do warstwy wyżej.

**Wymijanie przeszkód** (`flora_pilot_sense`, `p_avoid_n`, `p_avoid_mm`):
gdy strażnik trzyma jazdę w przód dłużej niż 1,5 s, pilot robi objazd przez
punkt pośredni: obrót o 45 st od bieżącego kursu, odcinek 700 mm, potem znowu
obrót i jazda na cel. Stronę wybiera z sektorów kamery przeszkód (więcej
wolnego miejsca w połówce wachlarza, sektor „nie wiem” liczy się jak zajęty;
przy remisie strona bliżej celu). Bez świeżej ramki kamery najpierw dwie próby
po stronie celu, potem druga strona. Każda kolejna próba po tej samej stronie
skręca o 25 st mocniej (do 90). Punkt pośredni musi leżeć w obszarze roboczym,
inaczej druga strona; gdy żadna nie pasuje albo po `p_avoid_n` objazdach
(domyślnie 4) koniec `failed / blocked`. Objazd nie omija strażnika: każdy
odcinek jedzie tylko za jego zgodą, obrót w miejscu strażnik puszcza zawsze.
Gdy objazd jest zablokowany od razu (robot przejechał mniej niż 200 mm),
pilot próbuje drugiej strony, licząc kąt od kursu, przy którym stanął
pierwszy raz. Poza tym nie pamięta przeszkód, każda próba patrzy na to, co
widać teraz.

**Szukanie luki** (`find_gap`): przy świeżym obrazie z kamery stałe kąty są
tylko zapasem. Pilot ocenia kierunki co 5 st od -120 do 120 st i długości
odcinka od 400 mm do `p_avoid_mm`. Odrzuca te, w których korytarz robota
(pół-szerokość 290 mm, próg `g_front_mm` + 80 mm) zahacza o przeszkodę,
sektor „nie wiem” leży do 30 st od kierunku, kurs był już w tym miejscu
zablokowany albo punkt wypada poza obszar. Z reszty bierze najkrótszą drogę
do celu, z karą za obrót, za przeszkodę na dalszej drodze i za zmianę strony.
`p_avoid_n` liczy objazdy bez zbliżenia do celu o co najmniej 200 mm.
Symulacja, 1000 losowych scen po 2-5 przeszkód (inne niż do strojenia): stałe
kąty 66,7 % dojazdów, luka 91,6 %; z zakłóconym obrazem 66,2 % i 85,6 %; bez
kontaktu z przeszkodą we wszystkich.
Wymaga `guard_en 1`, bo to strażnik mówi, że coś stoi. `tele/pilot` ma pola
`detour` (1 = jedzie objazdem) i `avoids`. Test hostowy `avoid` to symulacja
z donicami, płotem i obszarem roboczym.

**Pamięć przeszkód** (`mem_update`): do 64 punktów w układzie mapy, dopisywane
co 0,3 s poza obrotem, liczone od 2 potwierdzeń, zdejmowane, gdy kamera widzi
za nimi wolne z odległości do 70 cm, albo po 120 s. Pamiętane są tylko odczyty
do 65 cm. Obraz kamery przeszkód jest odbity lustrzanie (`FLORA_CAM_MIRROR`,
zmierzone 25.12.2026): do `cam-v0.1.4` sektory szły w złej kolejności i robot
omijał na złą stronę. Dzięki niej luka szukana jest do 120° w bok, a po
obrocie pilot nie wraca na przeszkodę, której już nie widzi. Symulacja, 1000
scen z zakłóceniami i gubieniem przeszkód: ogród 84,1 % -> 94,4 % dojazdów,
pokój 2,2 x 2,7 m 89,0 % -> 92,2 %, bez dotknięć. Kasowana przy nowym celu.

**Planowanie drogi** (`plan_path`): po zatrzymaniu i po każdym punkcie
pośrednim pilot szuka najkrótszej drogi do celu na siatce 49 x 49 co 100 mm
wokół robota (8 kierunków). Odcinek odpada, gdy zatrzymałby go strażnik
(korytarz 290 + 50 mm, próg `g_front_mm` + 40 mm) albo wychodzi z obszaru;
nieznane miejsca liczą się jako wolne. Jedzie do najdalszego punktu, do którego
można dojechać prosto, a wprost na cel dopiero, gdy droga jest wolna. Gdy planu
nie ma, zostaje szukanie luki. Te same sceny: ogród 94,4 % -> 99,9 %, pokój
92,2 % -> 95,2 %; układ z pokoju z 25.12.2026 (rząd przeszkód): 0-8 % -> 97-100 %.

Obrót w miejscu zamiast łuku: droższy na trawie, ale daje przewidywalny tor
(ważne przy przeszkodach i granicy obszaru) i prostą diagnostykę.

**Komendy:** `cmd/goto "x y [th]"`, `cmd/goto stop`, `cmd/turn "th"`, `cmd/scan`.
Ręczne `cmd/drive` przerywa zadanie pilota. Zadana prędkość ma termin ważności
300 ms.

**Poprawka z palika po dojeździe** (`flora_tagfix`, `p_fix`, domyślnie 1):
robot obraca się przodem do palika z mapy (1,2-5 m od osi kół, najmniejszy
obrót), stoi, aż filtr przyjmie 3 odczyty (najwyżej 15 s; 9 s, gdy palika nie
widać), i jedzie do celu od nowa: w tolerancji kończy od razu, inaczej
podjeżdża i ustawia zadany kurs. Zasłonięty palik zastępuje następny.
`p_fix 2` ogląda dwa paliki, `0` wyłącza. Do końca poprawki pilot jest zajęty.

**Skan palików** (`flora_scan`): znaczniki filtr bierze tylko na postoju,
a kamera widzi ok. 57 st, więc robot obraca się w miejscu krokami
(`p_scan_step`) z postojami (`p_scan_dwell`, domyślnie 7 s: klatka musi
powstać po zatrzymaniu, a detekcja trwa 2-3 s), pełne koło i powrót do kursu
początkowego. Wyzwalany po każdym dojeździe (`p_scan_stop 1`) albo w trakcie
jazdy, gdy niepewność pozycji przekroczy `p_scan_sigma` (kolejny najwcześniej
po 1 m jazdy).

**Wynik z planszy (22.11.2026):** 4 cele od (0, 0), wszystkie `done`,
prędkość 62-65 mm/s, obroty do 153 st, kurs w jeździe +-5 st. Przy
tolerancji 60 mm robot stawał 58-59 mm przed celem; po zmianie na 20 mm
trafiał w punkty.

### 10.4 Podlewanie (`flora_water`, `hub_water`)

**Histereza na medianie wilgotności:** < `dry_pct` (35%) trzeba podlać,
> `wet_pct` (55%) dość. Między dawkami (50 ml) wsiąkanie `soak_s` (600 s):
woda dochodzi do czujnika po minutach, podlewanie "aż czujnik pokaże mokro"
przelałoby doniczkę.

```
OK <-> DRY -> DOSING -> SOAK -> (OK | DRY)
NO_WATER | LIMIT | NO_SENSOR | FAULT (zatrzask)
```

**Zabezpieczenia:**

- limit dobowy 500 ml (okno 24 h od pierwszej dawki),
- pusty zbiornik wstrzymuje, powrót wody wznawia,
- 3 dawki z rzędu bez wzrostu wilgotności o 2% = czujnik wyjęty, spadnięta
  rurka albo zatkana pompka -> zatrzask do `cmd/water reset`,
- czujnik bez odczytu > 60 s wstrzymuje, pompka nie kończąca dawki > 180 s = awaria,
- dawka w kawałkach (pompka ma sufit czasu jednej pracy),
- podlewa tylko, gdy robot stoi i tryb energii pozwala,
- twarde limity pompki (sprzętowy timer, praca na sucho) zostają w `flora_pump`.

Dawki w ml wymagają kalibracji wydajności (`cmd/pump 10000` do menzurki,
`cmd/pump_cal <ml>`).

### 10.5 Szukanie słońca (`flora_seek`, `flora_mission`, `hub_mission`)

**Kiedy szuka** (wszystko naraz): jest dzień (słońce > 10 st, bez zegara
> 1000 lx); cień trwa `shade_hold_s` (600 s) - mały kontrast krzyża VEML
(< 0,55) lub najjaśniejszy czujnik < 15 000 lx (brak światła bezpośredniego) albo jasność < 50% niedawnego
maksimum; od poprzedniego ruchu minęło `min_dwell_s` (1800 s); minęła przerwa
po nieudanym szukaniu; obszar roboczy ustawiony.

**Jak szuka:** punkty próbne na łuku w promieniu 1500 mm co 45 st, do 5,
**po stronie przeciwnej do słońca** - przeszkoda rzucająca cień stoi między
robotem a słońcem, więc cień kończy się w kierunku od słońca albo na boki;
jazda w stronę słońca prowadzi pod sam płot. Kolejne punkty są sąsiednie.
W każdym robot stoi 20 s i uśrednia jasność. Światło bezpośrednie i wzrost
jasności 1,3 raza - zostaje od razu. Po ostatnim punkcie jedzie do
najlepszego z odwiedzonych. Środek robota trzyma się 400 mm od granicy obszaru.

**Pochmurny dzień** wygląda jak cień wszędzie, więc po szukaniu bez zysku
przerwa rośnie (3600 s, podwajana do 14 400 s), zerowana po udanym szukaniu.

**Maszyna stanów misji:**

| Stan | Znaczenie |
|---|---|
| `IDLE` | misja wyłączona |
| `DWELL` | stoi, obserwuje światło |
| `SEEK_MOVE` / `SEEK_MEASURE` | jedzie do punktu próbnego / mierzy |
| `WATER` | stoi, trwa podlewanie |
| `LOW_BATT` | energia nie pozwala jechać |
| `HOLD` | coś wstrzymuje autonomię (strażnik, ręczna jazda - na minutę, brak pozy) |
| `FAULT` | zatrzask: utyk napędu albo 2 szukania bez udanego przejazdu |

Podlewanie jest dozwolone zawsze, gdy robot stoi - także w `FAULT`: roślina
nie może uschnąć dlatego, że koło się zaklinowało.

Komendy: `cmd/area "xmin ymin xmax ymax"`, `cmd/mission seek|reset|stop`.

**Obszar roboczy** (`flora_area`, `hub_autocfg_area_eff`): prostokąt
w układzie mapy. Ręczny `cmd/area` ma pierwszeństwo, bez niego obszar to
prostokąt rozpięty na palikach z mapy (`cmd/tag`), jak w założeniach pracy
(paliki w narożnikach). Bok krótszy niż 1 m albo brak palików = obszar
nieokreślony, wtedy granica nie jest pilnowana (plansza w domu). Środek
robota trzyma się `HUB_AREA_MARGIN_MM` (500 mm) od granicy: tam szukanie
słońca kładzie punkty próbne i tylko tam pilot przyjmuje cel. Ręczna jazda
nie jest ograniczana. Bieżący obszar i jego źródło (`area_src`: `manual`,
`tags`, `none`) są w `config_seek` i `tele/pilot`.

### 10.6 Energia i sen (`flora_energy`, `hub_power`)

LiFePO4 4S ma płaską charakterystykę (większość pojemności między 13,3
a 12,8 V, poniżej 12,5 V napięcie leci szybko), więc progi są nisko i blisko,
a filtr długi (tau 30 s). Próbki z chwil dużego poboru (jazda, pompka) są
pomijane - napięcie pod obciążeniem mówi o rezystancji przewodów.

| Tryb | Próg | Co wolno |
|---|---|---|
| `NORMAL` | | wszystko |
| `SAVE` | < 12,6 V | bez jazdy, sen także w dzień (panel ma doładować baterię) |
| `SURVIVAL` | < 12,2 V | bez jazdy i bez podlewania, maszt wyłączony, długi sen (3600 s) |

Powrót do lepszego trybu wymaga napięcia o 0,3 V wyższego.

**Głęboki sen** (`sleep_en`): bryła wyłącza maszt i zasypia na zadany czas
(noc 1800 s), tylko gdy nic się nie dzieje: napęd i pompka stoją, misja
pozwala, brak OTA (i wersji czekającej na potwierdzenie), kalibracji
i nagrywania, minął minimalny czas od startu i od ostatniej komendy.
Wybudzenie to zwykły start: poza wraca z NVS. Śpiącego robota wyłącza się
wiadomością z flagą retain, którą odbierze po wybudzeniu
(`cmd/config/sleep_en 0`).

**Klucz MDD10A** (`mdd_key_en`): sterownik bierze ok. 50 mA w spoczynku,
więc stoi za kluczem; załączany przed jazdą, wyłączany po 10 s bez ruchu
(z DIR w stanie niskim). Pierwsza komenda po przerwie czeka ok. 100 ms na rozruch.

---

## 11. Łączność zewnętrzna: WiFi, MQTT, OTA

### 11.1 WiFi i wybór brokera

`flora_wifi`: `esp_wifi_connect()` próbuje dokładnie raz, więc ponawianie
jest w komponencie - odstęp rośnie wykładniczo, ma sufit i losowy rozrzut.

WiFi jest tylko w NVS. Robot bez niego podnosi samo radio i czeka na
konfigurację przez Bluetooth. `flora_net` - łańcuch prób, aż broker odpowie:

1. sieć i serwer z NVS (zmieniane zdalnie),
2. ta sama sieć, ale adres serwera z firmware i login z produkcji,
3. poprzednia sieć WiFi, która doprowadziła do brokera (`wifi_prev_*`,
   robot zapisuje ją sam), z tymi samymi dwoma wariantami serwera,
4. tylko z `CONFIG_FLORA_DEV_BROKER` (domyślnie wyłączone): broker na
   komputerze deweloperskim po nazwie mDNS, bez haseł.

Gdy żadna próba nie wyjdzie (np. router startuje dłużej niż robot), w tle
ponawiana jest ostatnia działająca sieć. Po połączeniu bryła publikuje `net`,
a głowica `headnet` (retain): sieć faktyczną, zapisaną i powód, gdy to nie ta sama.
Test hostowy z atrapami: `components/flora_net/host`.

**Tożsamość robota** (`flora_id`): numer seryjny i hasło są w osobnej
partycji NVS `fctry` (0x22000), jeden obraz dla bryły i głowicy. Numer jest
loginem do brokera i `/ota/`, bazą tematów i częścią `client_id`. Firmware jest
wspólny dla wszystkich robotów, a OTA i `idf.py flash` partycji nie ruszają.
`config/mqtt_pass` w NVS ma pierwszeństwo (zmiana hasła bez kabla), ale tylko dla
tego samego numeru. Płytka bez partycji to `robot1` z hasłem z NVS.
Nowy robot: `tools/factory/new_robot.py`, konto na serwerze: `tools/server/robot.sh`.

**Konfiguracja przez Bluetooth** (`hub_ble`): włącza się, gdy robot nie ma
ustawionego WiFi, po 2 min bez serwera albo po `cmd/ble on`; po odzyskaniu
serwera wyłącza się i zwalnia RAM. Szyfrowanie to protocomm Security 2, kodem jest
`pop` z partycji `fctry` albo `config/ble_pass`; bez kodu Bluetooth nie działa.
Nowa sieć jest sprawdzana bez restartu i zapisywana dopiero, gdy robot się z nią
połączy. Na końcu apka pobiera login robota do serwera i przechodzi na MQTT.
Protokół: `hub/main/hub_ble.h`, apka: `core/src/ble.ts` i ekran `dodaj.tsx`,
klient na komputer: `tools/ble/flora_ble.py`.

**Przycisk BOOT** (`hub_button`), trzymany podczas pracy: 3-10 s włącza Bluetooth
na 10 min, 10-30 s robi reset (kasuje WiFi, przestrzeń `auto`, mapę palików, pozę,
współrzędne i bufor telemetrii; zostają kalibracje, login do serwera i `fctry`).
Działa po puszczeniu, a kasowanie odbywa się na początku następnego startu.
Dioda RGB: niebieska od 3 s, czerwona od 10 s, miga na niebiesko przy
włączonym Bluetooth.

### 11.2 MQTT

Baza tematów `flora/<numer seryjny>/`. Payloady to płaski JSON z jednostkami
w nazwach pól (wprost do Telegrafa); nazwy pól logicznych i tekstowych są
unikalne w całej telemetrii (wymóg parsera Telegrafa).

**Grupy tematów bryły:**

| Prefiks | Treść |
|---|---|
| `status` | online / offline (retain + testament) |
| `net` | sieć, w której bryła faktycznie jest: `ssid`, `want`, `src`, `fail` (retain) |
| `wifi_scan` | sieci w zasięgu, odpowiedź na `cmd/wifi_scan` (bez retain) |
| `tele/*` | stan bryły: `drive`, `pid`, `pose*`, `nav_sun`, `power`, `soil`, `sonar`, `temp`, `pump`, `mast`, `sys`, `safety`, `pilot`, `water`, `mission`, `energy`, `sleep`, `rec`, `track_cal`, `wheel_cal`, `boot`, `log`, `ota`, `spool` |
| `head/*` | wiadomości głowicy i tagcamu przekazane przez bryłę: `attitude`, `sun`, `weather`, `status`, `hello`, `mag`, `mag_cal`, `level_cal`, `obstacles`, `tags`, `cam`, `link`, `sys` |
| `config_*` | bieżąca konfiguracja (retain): `config_nav`, `config_drive`, `config_auto`, `config_guard`, `config_pilot`, `config_water`, `config_seek`, `config_energy`, `config_spool`, `config_cal`, `config_tags/<id>` |
| `buf/*` | zaległości z bufora bryły: `buf/tele/<nazwa>`, `buf/head/<nazwa>`, treść z polem `ts` (czas pomiaru) |
| `cmd/*` | komendy (lista w załączniku 18.3), odpowiedź na `ack/<komenda>` |
| `rec/data` | nagranie przejazdu |

ATTITUDE (20 Hz) publikowane najwyżej 5 Hz, MAG_INFO 1 Hz.

**Bufor na czas braku połączenia** (`flora_spool`, `hub_spool`, wymaganie
T-04). Bez połączenia `flora_mqtt_publish` oddaje publikację do odpływu
offline zamiast ją porzucić. Bryła zapisuje do partycji flash `spool` (4 MB)
tylko pomiary warunków i pozę: `tele/power`, `soil`, `temp`, `water`, `pose`
(wariant główny), `head/weather`, `head/sun`, każdy temat najwyżej raz na
`spool_s` (domyślnie 60 s, ok. 2 MB na dobę, czyli ok. 2 dni bez sieci).
Szybkie tematy diagnostyczne idą tylko na żywo, a wiadomości głowicy spoza
listy (np. wynik kalibracji) czekają nieodczytane do połączenia.

- Format: dziennik rekordów w sektorach po 4 kB w kółko, pełny bufor kasuje
  najstarszy sektor. Magic rekordu zapisywany na końcu i CRC32, więc
  przerwany zapis jest wykrywany przy skanie po starcie; znacznik
  „wysłane” to bajt programowany z 0xFF na 0x00, bez NVS. Przeżywa reset,
  deep sleep i zanik zasilania.
- Czas: rekord ma czas unix, gdy zegar jest ustawiony; bez zegara czas od
  startu i identyfikator rozruchu, przeliczany po synchronizacji SNTP w tym
  samym rozruchu (z innego rozruchu odrzucany, licznik `no_time`).
- Wysyłka po połączeniu: partie po 20, QoS 1, na `buf/<temat>` z polem `ts`;
  partia oznaczana jako wysłana dopiero, gdy outbox klienta jest pusty
  (broker potwierdził). Zerwanie = partia idzie jeszcze raz; duplikat
  nadpisuje ten sam punkt w InfluxDB. Telegraf ma na `buf/#` osobne wejście
  z `json_time_key = "ts"`, więc punkty trafiają w te same serie co na żywo,
  z czasem pomiaru. Sen czeka na wysyłkę zaległości najwyżej 60 s.
- Stan na `tele/spool` co 10 s: `pending`, `stored`, `sent`, `dropped`,
  `bad`, `no_time`, `errors`, `oldest_s`. Przełączniki `spool_en` (domyślnie
  1) i `spool_s` w `config_spool`. Bez partycji (stara tablica) bufor się nie
  włącza i telemetria działa jak dawniej.

### 11.3 Konfiguracja zdalna

`cmd/config/<klucz> <wartość>` zapisuje do NVS, `-` kasuje (powrót do
wartości wkompilowanej). Przestrzenie NVS bryły: `calib` (kalibracje,
geometria, PID, mapa palików, poza), `net` (WiFi, broker), `auto`
(autonomia, obszar), `sys` (licznik startów). Głowica ma własną partycję
NVS (`head`: offset żyroskopu, magnetometr, poziom, sieć).

Decyzje w `flora_store`: odczyt nie zapisuje domyślnej (bez cichego zużycia
flasha), zapis zatwierdzany od razu (kalibracja musi przetrwać odcięcie
zasilania), float jako u32 przez przepisanie bitów.

### 11.4 Diagnostyka zdalna (`flora_diag`)

- `tele/log` - ostrzeżenia i błędy (W, E) z logu ESP; kolejka trzyma je
  także bez połączenia, więc błędy ze startu i z przerwy w sieci wychodzą
  po połączeniu; poziom zmieniany `cmd/log "<tag> <poziom>"`,
- `tele/boot` (retain) - wersja firmware, data budowania, powód ostatniego
  restartu (`panic`, `task_wdt`, `brownout`... = awaria), licznik startów
  (wykrywanie pętli restartów), informacja o wycofaniu wersji.

### 11.5 Aktualizacja przez sieć (OTA)

Tablica partycji (`hub/partitions.csv`, `node/partitions.csv`): NVS 24 kB,
`otadata`, `phy_init`, rezerwa 64 kB na zrzut awarii, dwa sloty aplikacji
po 3 MB (obraz ok. 1,1 MB), w bryle dodatkowo `spool` 4 MB na bufor
telemetrii (na końcu, od 0x630000). NVS zostało w miejscu z układu jednoaplikacyjnego,
więc przejście na OTA nie skasowało kalibracji. Tablicy nie da się zmienić
przez OTA.

**Przebieg** (`flora_ota`):

1. `git tag hub-v1.2.0 && git push` - CI buduje firmware i wgrywa na serwer,
   serwer liczy SHA-256 i zapisuje manifest,
2. komenda `cmd/ota latest` albo `cmd/ota hub-v1.2.0` (napęd i pompka muszą stać),
3. robot pobiera manifest i obraz po HTTPS **wyłącznie z serwera swojego
   brokera** (komenda podaje wersję, nigdy adres), logując się tym samym
   kontem co do brokera (binarka nie może być publiczna),
4. `esp_https_ota` zapisuje do wolnego slotu, potem SHA-256 zapisanych bajtów
   porównywane z manifestem - niezgodność przerywa,
5. restart do nowej wersji **"na próbę"** (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`):
   potwierdza się sama po 60 s stabilnego połączenia z brokerem; bez
   połączenia przez 5 min albo po awarii przed potwierdzeniem bootloader
   wraca do poprzedniej wersji (`rolled_back` w `tele/boot`).

Jedyne, czego nie da się naprawić zdalnie, to wersja, która nie umie się
połączyć - stąd kryterium potwierdzenia. Głowica działa tak samo z tagami
`head-v...`, a moduł kamery przeszkód z tagami `cam-v...`.

**Moduł kamery** (`tagcam/main/cam_net.c`) ma WiFi tylko na żądanie, żeby nie
brać prądu na radio bez potrzeby (procesor nie zasypia, śpi tylko kamera): `headcmd/cam_wifi <s>` (60-3600, `0` wyłącza),
a głowica przekazuje to po kablu razem z siecią i loginem (`FLORA_MSG_WIFI`,
`FLORA_MSG_ROBOT`). WiFi rusza też samo, gdy nowa wersja czeka na potwierdzenie
albo głowica milczy minutę od startu modułu. Po czasie moduł restartuje się bez
sieci. Tematy: `camstatus`, `head/camlog`, `head/camboot`, `head/camsys`,
`head/camota`; komendy `camcmd/<x>` (`log`, `reboot`, `ota`, `wifi`,
`config/cam_h_mm`, `config/cam_fwd_deg`) z odpowiedzią na `camack/<x>`. Strona do szukania błędów
(`debug.html`): `http://<adres>/`, adres jest w logu modułu. Pokazuje obraz z nakładką
detektora, stan modułu i logi od startu; tylko odczyt, w sieci lokalnej, bez hasła.

---

## 12. Infrastruktura serwerowa i CI/CD

### 12.1 Stos na serwerze (`tools/server/`)

| Usługa | Obraz | Rola |
|---|---|---|
| Caddy | `flora-caddy` | HTTPS z Let's Encrypt, reverse proxy: Grafana `/`, panel `/panel/`, pliki OTA `/ota/`, MQTT po WebSocket `/mqtt` |
| Mosquitto | `flora-mosquitto` | broker MQTT z TLS na 8883, konta i ACL (roboty, `panel`, telegraf) |
| Telegraf | `flora-telegraf` | subskrypcja tematów, parser JSON, zapis do InfluxDB |
| InfluxDB 2.7 | oficjalny | baza szeregów czasowych, bez portów na zewnątrz |
| Grafana | `flora-grafana` | dashboard "Flora robot", provisioning źródła i paneli |

Konfiguracja jest wbudowana w obrazy, na serwerze leżą tylko sekrety
(`.env`, hasła brokera, certyfikaty) i dane. Porty wystawione przez Dockera
omijają `ufw`, dlatego InfluxDB i zwykłe MQTT nie mają `ports:`. Certyfikat
dla brokera odnawiany cronem (`renew-certs.sh`). `setup.sh` generuje losowe
hasła, zakłada konta i stawia stos.

Lokalna wersja do pracy na laptopie: `tools/telemetry/docker-compose.yml`
(bez TLS) i `tools/dashboard/mosquitto.conf`.

### 12.2 CI/CD (`.github/workflows/`)

| Workflow | Wyzwalacz | Działanie |
|---|---|---|
| `tests.yml` | każdy push | `tools/host_tests.sh` z AddressSanitizer i UBSan |
| `hub.yml` | tag `hub-vX.Y.Z` | build firmware bryły (wersja w obrazie = tag), wgranie przez SSH na serwer OTA |
| `head.yml` | tag `head-vX.Y.Z` | to samo dla głowicy |
| `server.yml` | tag `server-vX.Y.Z` | build obrazów Docker, push do ghcr.io, wdrożenie |

**Wdrożenie serwera:** osobny użytkownik `deploy` bez powłoki, jego klucz SSH
może wywołać tylko `flora-deploy` z argumentem (wymuszona komenda).
`flora-deploy` ustawia wersję w `.env`, pobiera obrazy, `up -d`, test zdrowia,
przy awarii powrót do poprzedniej wersji. W trybie `ota ...` zapisuje
firmware i liczy SHA-256 do manifestu. Prefiksy tagów oddzielają wersje
serwera i firmware.

---

## 13. Narzędzia deweloperskie

### 13.1 Panel WWW (`ui/`)

Aplikacja Vite + React + TypeScript, łącząca się z brokerem przez WebSocket
(lokalnie `ws://<ip>:9001`, zdalnie `wss://<serwer>/mqtt`). Backendu nie ma.
Obraz `flora-caddy` buduje ją (razem z testami rdzenia) i serwuje pod
`/panel/`. Uruchomienie i symulator: `ui/README.md`.

- `ui/packages/core` - wspólny rdzeń bez DOM (do użycia też w apce): typy
  payloadów tematów z odnośnikami do plików firmware, store, model mapy,
  kafelki i lista uwag, dead-man jazdy, połączenie MQTT. Testy vitest.
- `ui/apps/panel` - dwa widoki. **Ogólny**: kafelki (co robi robot,
  bateria, gleba, woda, pogoda, kurs, przeszkody), mapa i lista uwag.
  **Szczegółowy**: zakładki Jazda (dalmierze), Mapa (warianty EKF), Automatyka
  (przyciski awaryjne, przełączniki `config_auto`, stan strażnika, pilota,
  misji, podlewania i energii, edytowalne grupy `config_*`), Bryła, Głowica,
  Kalibracje, Serwis (NVS, komendy, OTA obu jednostek), Logi, Tematy
  (wszystko surowo). Sterowanie z boku (strzałki, spacja = STOP, dead-man).
  Komendy ruszające robotem wymagają podwójnego kliknięcia. Układ
  responsywny (telefon).
- `ui/apps/mobile` - apka na iPhone'a (Expo): stan robota, mapa z jazdą do punktu,
  jazda ręczna, podlewanie, ustawienia (też WiFi robota) i STOP na każdym ekranie.
  STOP zatrzymuje napęd i pompkę oraz wyłącza misję i trwające podlewanie, bo samo
  `cmd/drive stop` ich nie kończy (`core/stop.ts`).
- **Zdjęcie pod mapą** (`core/backdrop.ts`): ortofotomapa z Geoportalu (WMS, bez
  klucza) albo własne zdjęcie, dopasowane do co najmniej 2 palików. Leży tylko
  w telefonie, robot o nim nie wie.
- `ui/tools/fake-robot.ts` - symulator robota na osobnym brokerze
  (`ui/tools/mosquitto-sim.conf`, porty 18830/19001, prefiks `sim/`), żeby
  udawane dane nie trafiły do telemetrii.

### 13.2 Historia i eksport

Telegraf -> InfluxDB -> Grafana. `tools/telemetry/export_run.py` zrzuca
przedział czasu z Grafany do katalogu `testy/<data>-<nazwa>/`, po jednym
CSV na temat, z wyciętą nazwą sieci WiFi i adresami IP (repo publiczne).

### 13.3 Nagrania (`tools/rec/`)

`record.py --start -o plik.log` (zapis `rec/data` przez `mosquitto_sub`,
kontrola luk w numeracji), `plot.py` (trajektorie wariantów + znaczniki).

### 13.4 Wizja (`tools/vision/`, sama biblioteka standardowa Pythona)

- `collect.py` - zbieranie klatek RAW (RGB565, nie JPEG: kompresja 4:2:0
  psuje chrominancję, na której stoi detekcja) z migawką telemetrii MQTT,
- `ground.py` - prototyp wykrywania przeszkód (nakładka PNG + JSON na
  klatkę, `--grid` rysuje siatkę wycinków),
- `synth.py` - syntetyczne klatki o znanej odpowiedzi (fugi, cień, przeszkoda),
- `focus.py` - ocena ostrości.

### 13.5 Inne

- `dev.sh` - wrapper na `idf.py` z wykrywaniem portu,
- testy rozruchowe (`bringup_*.c`) - każdy element sprzętu uruchamiany
  osobno, zostawione w kodzie do ponownego użycia po zmianach sprzętu,
- `docs/CZESTE_BLEDY.md` - objawy z logu i ich przyczyny (I2C, zasilanie
  masztu, łącza, sieć, porty).

---

## 14. Testy i weryfikacja

### 14.1 Piramida testów

```
                  +---------------------------+
                  | przejazdy na robocie       |  docs/DZIENNIK_TESTOW.md, testy/*.csv
                  +---------------------------+
                + ręczne testy sprzętu i kalibracje +  docs/TESTY_RECZNE.md
              +---------------------------------------+
              | odtwarzanie nagrań (replay)            |  ten sam EKF na danych z robota
            +-------------------------------------------+
            | parzystość C vs Python (wizja)             |  27/27 klatek
          +-----------------------------------------------+
          | testy hostowe czystego C + ASan/UBSan, CI      |  tools/host_tests.sh
          +-----------------------------------------------+
```

### 14.2 Testy hostowe

`sh tools/host_tests.sh` (lokalnie i w CI): `pid`, `nav`, `heading`,
`guard`, `pilot`, `scan`, `area`, `avoid`, `water`, `energy`, `seek`, `mission`, `spool`,
`replay` (syntetyczne nagranie z `simlog.c` odtwarzane `replay.c`)
i kompilacja runnera `flora_ground`. Przykłady scenariuszy:

- **nav:** symulacja kwadratu 5 x 5 m, bramki słońca, przypadek skoku kursu
  głowicy o 154 st (z prawdziwego przejazdu), test toru na syntetycznym
  nagraniu (`replay_test.sh`),
- **heading:** kalibracja magnetometru na symulowanej płytce przechylonej
  o 5,7 st z hard iron (12, -7, -40), kurs na pochyłości, filtr Kalmana,
  wykrywanie zakłóceń,
- **pid:** symulowany silnik DC,
- **pilot:** symulacja napędu różnicowego,
- **seek/mission:** symulowany ogród z cieniem.

Sanitizery łapią wyjście poza tablicę i niezdefiniowane zachowanie, ale
NIE przepełnienie stosu zadania na ESP (na komputerze stos ma megabajty).

### 14.3 Ręczne testy i kalibracje (`docs/TESTY_RECZNE.md`)

Uporządkowana lista z zależnościami: przygotowanie -> głowica (offset żyro,
poziom, magnetometr, kierunek kursu, kompensacja przechyłu, ZUPT, zakłócenia)
-> EKF (poślizg, reset pozy, nagranie, zgodność odtworzenia, zapamiętywanie
pozy, kwadrat 5 x 5 m) -> odometria i napęd (koła, rozstaw, PID, utyk,
dead-man) -> kamera znaczników i mapa palików -> kompas słoneczny ->
przeszkody -> czujniki bryły -> funkcje autonomiczne po kolei.

### 14.4 Wyniki z planszy (22.11.2026)

Plansza 2,5 x 2 m w pomieszczeniu, kratka 0,5 m, jeden znacznik tag36h11
(152 mm) w (1485, 0), kamera 83 cm nad podłogą. Trasa po kratce z postojami
ok. 15 s. Błąd = odległość od narożnika kratki [mm]; samo ustawienie
robota na kratce to ok. +-2-3 cm.

**Przejazd 3** (magnetometr po kalibracji, rozstaw 384,7 mm):

| Punkt | Odometria | Odom + znacznik | Odom + głowica | Pełny |
|---|---|---|---|---|
| (500, 0) | 37 | 82 | 33 | 81 |
| (500, -500) | 59 | 38 | 58 | 48 |
| (0, -500) | 63 | 41 | 51 | 38 |
| (-500, -500) | 66 | 65 | 38 | 57 |
| (-500, 0) | 92 | 23 | 88 | 38 |
| (0, 0) | 73 | 49 | 56 | 30 |
| (1000, 1000) | 36 | 21 | 153 | 86 |
| (-500, 1000) | 49 | 41 | 67 | 74 |
| **średnio** | **59** | **45** | **69** | **56** |
| kurs na końcu | -2,8 st | -4,5 st | 3,9 st | 0,2 st |

**Wnioski:**

1. Rozstaw kół był główną przyczyną błędu kursu odometrii: -23,5 st na
   końcu trasy przy 390 mm, -2,8 st przy 384,7 mm (przejazd 2 vs 3).
2. Odometria + znacznik najlepsze (średnio 4,5 cm), na poziomie dokładności
   ustawienia robota; znacznik pomaga tylko, gdy jest w kadrze.
3. Magnetometr w pomieszczeniu powstrzymuje narastający błąd kursu (koniec
   przejazdu 2: pełny 46 mm, odometria 146 mm), ale lokalnie ciągnie kurs
   o kilka stopni (róg (1000, 1000): 14-15 cm); głowica sama oznaczyła tam
   pole jako zakłócone.
4. Znaczniki przesuwają pozycję o ok. 3-5 cm do tyłu - najpewniej `cam_x_mm`
   zmierzone na oko.
5. Jeden znacznik nie wyznacza kursu: kurs i y wymieniają się, gdy kurs
   z głowicy jest słaby; potrzebny drugi znacznik w innym kierunku.

Strojenie PID i test pilota z tego dnia - rozdziały 6.3 i 10.3. Pełny
opis, wszystkie przejazdy i dane: `docs/DZIENNIK_TESTOW.md`,
`testy/2026-11-22-plansza/`.

---

## 15. Bezpieczeństwo działania

Warstwy, od najniższej:

| Warstwa | Mechanizm |
|---|---|
| sprzęt | rezystory ściągające na GPIO pompki i klucza MDD10A (nic nie rusza przy resecie), bezpiecznik, BMS baterii |
| sterownik napędu | strażnik utyku (bezruch, nadprąd) na `esp_timer`, zatrzask |
| sterownik pompki | każda dawka ucinana sprzętowym timerem, sufit czasu, praca na sucho, limit dobowy |
| pętla napędu | jedno wąskie gardło (`hub_drive`), termin ważności zadanej (dead-man 1,5 s ręcznie, 300 ms pilot) |
| strażnik | weto kierunkowe (kamera, sonary), przechył, napięcie, świeżość danych; zawieszony strażnik = stop; "nie wiem" = zajęte |
| autonomia | osobny przełącznik każdej funkcji (wdrażanie i testy pojedynczo, docelowo wszystkie włączone), zatrzaski awarii (`FAULT`) zdejmowane ręcznie |
| polityka energii | tryby SAVE/SURVIVAL odbierają jazdę i podlewanie przed odcięciem przez BMS |
| OTA | blokada przy jadącym napędzie i pracującej pompce, SHA-256, próba z automatycznym powrotem |
| sieć | TLS, hasła tylko w NVS, ACL brokera, osobne konta (robot, panel, telegraf), wdrożenie przez wymuszoną komendę SSH |
| protokół UART | CRC, walidacja długości do typu, wersja kontraktu, idempotentne komendy |

---

## 16. Kluczowe decyzje projektowe

| Decyzja | Uzasadnienie |
|---|---|
| trzy mikrokontrolery zamiast jednego | IMU z dala od silników, kamery z różnymi formatami i obiektywami, sterownik kamery to jedna konfiguracja na układ |
| monorepo ze wspólnymi komponentami | kontrakt wiadomości fizycznie jednym plikiem, wspólne sterowniki i infrastruktura |
| logika w czystym C | testy na komputerze i w CI, odtwarzanie nagrań tym samym kodem, parzystość prototypów |
| surowe pomiary w dół | filtr w bryle sam waży informacje; wyliczanie pozycji w kamerze odebrałoby mu niepewność |
| stan EKF z `b` (kurs osi mapy) | jedno miejsce na deklinację, montaż głowicy i obrót mapy; bez znaczników nie psuje niczego |
| warianty filtru równolegle | uczciwe porównanie fuzji na identycznej trajektorii |
| filtr Kalmana kursu w głowicy | dryf żyroskopu na bieżąco (temperatura), znana niepewność, bramka na zakłócenia |
| kalibracja magnetometru 3D z inklinacją | robot obraca się tylko wokół pionu, `oz` nierozróżnialne z ruchu; bez tego 20 st błędu na skarpie |
| słońce pomocnicze z bramkami | zły kurs gorszy niż brak kursu |
| znaczniki tylko na postoju + skan krokami | wolna kamera (0,3-0,5 kl/s), wąskie pole widzenia |
| przeszkody przez naukę podłoża, po barwie | brak uczenia, odporność na cień, działa na różnych nawierzchniach |
| siatka polarna 16 sektorów | widok z nadiru; zapis łączy się z sonarami i wystarcza do weta kierunkowego |
| "nie wiem" różne od "wolne" | mylenie ich kończy się wjechaniem w nierozpoznaną przeszkodę |
| UART 57600 z zapasem | niesymetryczny kabel obok przewodów silnikowych, ruch tylko 7% łącza |
| telemetria bez ACK, komendy z ACK i idempotentne | różne wymagania niezawodności, dostarczanie co najmniej raz |
| JSON z jednostkami w nazwach pól | wprost do Telegrafa, samoopisujące się dane |
| konfiguracja w NVS | strojenie w terenie bez kompilacji |
| hasło brokera tylko w NVS | nie trafia do repo ani do binarek OTA |
| OTA z potwierdzeniem po połączeniu | jedyna wersja nienaprawialna zdalnie to ta, która nie umie się połączyć |
| radio i podgląd kamery wyłączone w pracy | energia, tempo wizji, ciepło modułu |
| osobny przełącznik każdej funkcji autonomicznej | bezpieczne wdrażanie krok po kroku na sprzęcie; docelowo wszystkie włączone |

---

## 17. Ograniczenia, stan prac i dalszy rozwój

### 17.1 Stan na 26.11.2026

**Działa na sprzęcie:** napęd z pętlą prędkości (PID nastrojony na planszy),
odometria i EKF z wariantami, kurs z głowicy z kalibracją magnetometru 3D,
AprilTag i korekta pozycji, pilot (jazda do punktu), pomiar prądu,
czujniki bryły, telemetria, panel, Grafana, OTA, nagrywanie i odtwarzanie,
wykrywanie przeszkód (w sektorach, bez centymetrów).

**Napisane i przetestowane na komputerze, na razie wyłączone do testów
na sprzęcie (docelowo włączone):**
strażnik (częściowo), podlewanie, szukanie słońca, sen i polityka energii,
klucz MDD10A.

### 17.2 Rzeczy tymczasowe do cofnięcia

Moc WiFi w `hub/sdkconfig`,
`FLORA_HEAD_CAM_NET_DEFAULT 0`.

### 17.3 Znane ograniczenia

- **odległości przeszkód** wymagają zmierzonej wysokości obiektywu tagcamu
  (dziś 0 - sektory "nie wiem"),
- **metoda przeszkód:** szerokie przeszkody (> ok. 15% pierścienia) i odblaski;
  brak sesji dziennych,
- **magnetometr** w pomieszczeniu lokalnie ciągnie kurs; inklinacja miejsca
  do wpisania z NOAA z dokładnością 0,5 st,
- **jeden znacznik** nie wyznacza kursu - potrzebne co najmniej dwa w różnych kierunkach,
- **energia po napięciu:** przy LiFePO4 napięcie spoczynkowe między 30 a 90%
  zmienia się o ok. 0,3 V - do zastąpienia licznikiem kulombów,
- **stan misji w RAM** ginie przy głębokim śnie,
- **odometria** dryfuje z masą robota (zbiornik się opróżnia),
- **RST multipleksera** niepodłączony na PCB głowicy.

### 17.4 Dalszy rozwój (`docs/TODO.md`)

- licznik kulombów (`flora_soc`): całka prądu z INA226, kotwice SoC na końcu
  ładowania i po odpoczynku, stan w pamięci RTC, polityka energii po SoC,
  bilans dobowy Wh (panel 20 W vs zużycie),
- strażnicy napędu 5-8: żyroskop vs odometria (luźny zębnik, buksowanie),
  nasycenie PID i prędkość vs model, I2t (przegrzanie), asymetria L/P,
- punkt odniesienia do oceny EKF (taśma, punkty kontrolne, kamera z góry),
- mapa trajektorii w panelu, dzienna dawka światła (DLI) z VEML7700,
- samouczenie mapy znaczników (mini SLAM), kalibracja magnetometru 3D zdjętej
  głowicy, powiadomienia, pogoda w decyzji o podlewaniu, timelapse rośliny,
  aplikacja mobilna (MQTT przy WiFi, BLE do bryły bez WiFi), PWA panelu.

---

## 18. Załączniki

### 18.1 Parametry liczbowe

| Wielkość | Wartość |
|---|---|
| przełożenie / enkoder | 270:1, 11 PPR, x4 -> 11 880 zliczeń/obrót koła |
| średnica koła (skuteczna) | 124 mm |
| rozstaw kół (kalibracja) | 384,7 mm |
| prędkość maks. silników / `pid_vmax` | ok. 240 mm/s / 150 mm/s |
| pętla napędu / nawigacji / strażnika / pilota | 50 / 50 / 20 / 20 Hz |
| fuzja głowicy / ATTITUDE / magnetometr | 60 / 20 / 10 Hz |
| wykrywanie przeszkód | 4 Hz, 233 ms/klatkę, 16 sektorów x 12 pierścieni |
| AprilTag | 0,3-0,5 kl/s, tag36h11, ogniskowa 320 px, zasięg ok. 12 m (300 mm) |
| UART bryła-głowica / głowica-tagcam | 57600 (obecnie 115200) / 115200 |
| ramka | maks. 72 B (6 nagłówek + 64 dane + 2 CRC) |
| bateria / panel | LiFePO4 4S 12,8 V 12 Ah / 20 W |
| progi energii | SAVE 12,6 V, SURVIVAL 12,2 V, histereza 0,3 V; strażnik 11,8 V |
| sloty OTA | 2 x 3 MB, obraz ok. 1,1 MB |

### 18.2 Mapa pinów bryły

| GPIO | Funkcja | GPIO | Funkcja |
|---|---|---|---|
| 1 | czujnik gleby (ADC1_CH0) | 13 | TRIG sonarów |
| 6 / 7 | PWM / DIR lewego silnika | 14 / 21 / 47 | ECHO sonarów A / B / C |
| 4 / 5 | PWM / DIR prawego silnika | 15 / 16 | enkoder prawy A / B |
| 8 / 9 | I2C SDA / SCL (INA226) | 17 / 18 | enkoder lewy A / B |
| 10 | poziom wody XKC-Y25 | 39 | klucz 12 V masztu |
| 11 / 12 | UART do głowicy TX / RX | 40 | pompka (D4184) |
| 41 | DS18B20 (1-Wire) | 42 | klucz 12 V MDD10A |

### 18.3 Komendy MQTT bryły (`cmd/<nazwa>`)

| Komenda | Argument | Działanie |
|---|---|---|
| `drive` | `fwd`/`back`/`left`/`right`/`stop` albo `"L R"` (-100..100, % `drive_power` na koło) | ręczna jazda (dead-man 1,5 s) |
| `drive_power` | 0..100 | moc ręcznej jazdy; w trybie `pid` procent `pid_vmax` |
| `goto` | `"x y [th]"` / `stop` | jazda do punktu |
| `turn` | `"th"` | obrót do kursu |
| `scan` | - | skan palików |
| `area` | `"xmin ymin xmax ymax"` / `-` | obszar roboczy ręczny; `-` = z palików |
| `mission` | `seek` / `reset` / `stop` | szukanie słońca |
| `water` | `reset` | zdjęcie zatrzasku podlewania |
| `pump` | ms / `"ml N"` / `off` | pompka |
| `mast` | `on` / `off` | zasilanie masztu |
| `pose_reset` | `"x y th"` | ustawienie pozy |
| `tag` | `"id x y"` | palik w mapie (max 16) |
| `rec` | `on` / `off` | nagrywanie przejazdu |
| `pid_step` | `"v ms"` | skok prędkości do strojenia |
| `mag_cal` | `auto [s]` / `manual` | kalibracja magnetometru |
| `level_cal` | `auto` / krok | kalibracja poziomu |
| `head_gyro_cal` | - | offset żyroskopu głowicy |
| `track_cal` | `[n]` | kalibracja rozstawu |
| `wheel_cal` | `go [mm]` / `<mm>` | kalibracja kół |
| `pump_cal` | `<ml>` | wydajność pompki |
| `ina_cal` | `<A>` | bocznik INA226 |
| `stall_clear` | - | zdjęcie zatrzasku utyku |
| `sonar` | wybór | konfiguracja dalmierzy |
| `log` | `"<tag> <poziom>"` | poziom logów na MQTT |
| `config/<klucz>` | wartość / `-` | zapis do NVS |
| `ota` | `latest` / `hub-vX.Y.Z` | aktualizacja |
| `wifi_scan` | - | szuka sieci WiFi, wynik na `wifi_scan` |
| `ble` | `on` / `off` | konfiguracja przez Bluetooth na 10 min |
| `reboot` | - | restart |

### 18.4 Najważniejsze klucze konfiguracji

| Grupa | Klucze |
|---|---|
| sieć | `wifi_ssid`, `wifi_pass`, `mqtt_uri`, `mqtt_user`, `mqtt_pass` |
| geometria | `track_mm`, `wheel_mm`, `wheel_ratio`, `cam_x_mm`, `cam_y_mm`, `cam_yaw_deg`, `cam_h_mm`, `tag_h_mm` |
| miejsce | `site_lat`, `site_lon`, `mag_decl` |
| napęd | `drive_mode`, `pid_kp`, `pid_ki`, `pid_kd`, `pid_kff`, `pid_ks`, `pid_acc`, `pid_vmax` |
| czujniki | `soil_dry`, `soil_wet`, `pump_ml_s`, `ina_shunt` |
| przełączniki | `guard_en`, `pilot_en`, `water_en`, `mission_en`, `sleep_en`, `mdd_key_en` |
| strażnik | `guard_mask`, `g_sonars` (suma: 1 = A, 2 = B, 4 = C), `g_front_mm`, `g_rear_mm`, `g_tilt_deg`, `g_v_stop` |
| pilot | `p_vmax`, `p_wmax`, `p_tol_mm`, `p_fix`, `p_scan_stop`, `p_scan_sigma`, `p_scan_step`, `p_scan_dwell`, `p_avoid_n`, `p_avoid_mm` |
| podlewanie | `w_dry`, `w_wet`, `w_dose_ml`, `w_soak_s`, `w_day_ml` |
| szukanie słońca | `s_len_mm`, `s_ratio`, `s_hold_s`, `s_dwell_s` |
| energia | `e_v_save`, `e_v_surv`, `e_night_s`, `e_day_s` |

### 18.5 Gdzie szukać szczegółów w kodzie

| Temat | Plik |
|---|---|
| piny i stałe bryły | `components/flora_board/include/flora_board.h` |
| piny i stałe głowicy / tagcamu | `components/flora_head_board/include/flora_head_board.h`, `components/flora_cam_board/include/flora_cam_board.h` |
| kontrakt UART | `components/flora_msgs/include/flora_msgs.h` |
| ramka i parser | `components/flora_link/include/flora_link_frame.h` |
| EKF | `components/flora_nav/include/flora_ekf.h`, `flora_ekf.c` |
| takt nawigacji i warianty | `components/flora_nav/include/flora_navcore.h`, `flora_navcore.c` |
| kompas słoneczny | `components/flora_nav/include/flora_sungate.h`, `flora_sun.h`, `node/main/head_math.h` |
| kurs głowicy | `components/flora_heading/include/flora_hkf.h`, `flora_magcal.h`, `flora_magdist.h`, `node/main/head_fusion.c` |
| przeszkody | `components/flora_ground/include/flora_ground.h`, `flora_ground.c`, `tools/vision/ground.py` |
| AprilTag | `components/flora_tags/flora_tags.c`, `node/main/head_tags.c` |
| autonomia | `components/flora_{guard,pilot,seek,mission,water,energy}/include/*.h`, `hub/main/hub_autocfg.h` |
| napęd | `hub/main/hub_drive.h`, `components/flora_pid/include/flora_pid.h`, `components/flora_motors/include/flora_motors.h` |
| OTA | `components/flora_ota/flora_ota.c`, `tools/server/README.md` |
| testy | `tools/host_tests.sh`, `docs/TESTY_RECZNE.md`, `docs/DZIENNIK_TESTOW.md` |
