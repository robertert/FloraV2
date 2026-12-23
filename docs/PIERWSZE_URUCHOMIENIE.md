# Pierwsze uruchomienie i reset robota u klienta

Model docelowy (22.12.2026), jeszcze nie zaimplementowany. Zastępuje dzisiejszy
łańcuch prób z `components/flora_net/flora_net.c`. Ekrany: [`APKA_PROJEKT.md`](APKA_PROJEKT.md).

## 1. Zasada

Klient podaje **tylko swoje WiFi**. Adres serwera, loginy i hasła robot ma w sobie
od produkcji, klient ich nie widzi.

| Dane | Dziś | Docelowo |
|---|---|---|
| WiFi | wkompilowane, nadpisywane w NVS | tylko NVS, wpisane przez BLE |
| Adres serwera | wkompilowany, nadpisywany w NVS | wkompilowany (robot i apka) |
| Login i temat | `robot1` dla wszystkich | numer seryjny robota, np. `flora/f-7k3m2p/...` |
| Hasło serwera | NVS, wpisywane ręcznie | **osobne dla każdego robota**, wgrane na produkcji |
| Broker na Macu | trzecia próba | tylko w buildzie deweloperskim |

**Dlaczego hasło nie w kodzie:** ten sam firmware trafia do wszystkich robotów
i przez OTA, więc jedno wspólne hasło wyciągnięte z jednego egzemplarza otwiera
wszystkie. Dla klienta różnicy nie ma, i tak niczego nie wpisuje.

## 2. Tożsamość robota (produkcja)

Osobna partycja NVS `factory`, zapisywana raz kablem, nietykana przez reset i OTA:

- `serial` - numer seryjny, zarazem login i część tematu,
- `mqtt_pass` - hasło robota,
- `owner_user`, `owner_pass` - konto dla apki klienta,
- dane do sprawdzenia kodu parowania z naklejki.

Skrypt produkcyjny: losuje dane, zakłada oba konta na brokerze, wgrywa partycję,
drukuje naklejkę z kodem QR (numer i kod parowania). ACL: robot i jego właściciel
widzą tylko `flora/<serial>/#`. Tablicy partycji nie da się zmienić przez OTA,
więc istniejący robot wymaga jednego flashowania kablem.

## 3. Stany robota

| Stan | Kiedy | BLE | Sieć |
|---|---|---|---|
| **Nowy** | brak WiFi w NVS | włączone | - |
| **Działa** | WiFi zapisane i połączone | wyłączone | WiFi + serwer |
| **Szuka sieci** | WiFi zapisane, brak połączenia > 2 min | włączone | ponawia w tle |
| **Konfiguracja** | przycisk 3 s | włączone na 10 min | działa dalej |

W stanie **Nowy** robot nie jeździ i nie podlewa sam. W **Szuka sieci** pracuje dalej
według swoich ustawień: awaria routera nie może zatrzymać podlewania.

Zmiana sieci, która się nie uda, wraca do **poprzedniej działającej** (`wifi_prev`
w NVS), a nie do wkompilowanej.

## 4. Pierwsze uruchomienie

1. Klient włącza robota. Brak WiFi, więc dioda miga na niebiesko i startuje BLE.
2. W apce "Dodaj robota" i skan kodu z naklejki (albo wpisanie ręczne).
3. Apka łączy się po BLE. Kod dowodzi, że klient ma robota przed sobą.
4. Robot pokazuje sieci, które widzi. Klient wybiera i podaje hasło.
5. Robot łączy się od razu, bez restartu, i zgłasza wynik: złe hasło, brak sieci,
   brak internetu, serwer odpowiada. WiFi zapisuje dopiero po udanym połączeniu.
6. Bryła przekazuje WiFi i dane serwera głowicy (`FLORA_MSG_NET_CFG`).
7. Robot oddaje apce konto właściciela po szyfrowanym BLE. Apka trzyma je w pęku
   kluczy i przechodzi na MQTT.

Klient nie zakłada konta i nie zna adresu serwera.

## 5. Przycisk

Przycisk **BOOT** na płytce bryły (GPIO0). RST tylko restartuje układ i nie da się
go odczytać z programu. GPIO0 nie jest używany w `flora_board.h`.

| Przytrzymanie | Skutek | Dioda |
|---|---|---|
| < 3 s | nic | - |
| 3-10 s, puść | tryb konfiguracji na 10 min, nic nie kasuje | niebieska miga |
| ponad 10 s | reset do ustawień klienta | czerwona szybko, potem restart |

- **Trzymać podczas pracy, nie przy włączaniu.** BOOT wciśnięty przy starcie
  wprowadza ESP w tryb wgrywania i robot wygląda na martwego.
- Reset najpierw zatrzymuje napęd i pompkę.
- Głowica przycisku nie potrzebuje: czyści się na polecenie bryły po UART.
  Gdy jest wyłączona, polecenie czeka na jej włączenie.
- BOOT siedzi w obudowie, więc na start wystarczy. Dla klienta lepszy będzie
  przycisk na zewnątrz, na zwykłym wolnym GPIO (nie równolegle do BOOT).

### Co kasuje reset

| Kasuje | Zostaje |
|---|---|
| WiFi (obecne i poprzednie), nadpisany adres serwera | partycja `factory` |
| przestrzeń `auto`: przełączniki, progi, obszar roboczy | kalibracje kół, PID, pompki, IMU, gleby |
| `tag_map`, `nav_pose`, `site_lat`, `site_lon`, `mag_decl` | licznik startów |
| niewysłana telemetria (`spool`), sparowane telefony | wersja firmware |

Pułapka: mapa palików, poza i współrzędne leżą dziś w tej samej przestrzeni `calib`
co kalibracje. Resetu nie można zrobić przez `nvs_erase_all`, trzeba kasować po kluczach.

## 6. BLE: gotowy komponent zamiast własnego

Do wyboru sieci i hasła użyć `espressif/network_provisioning` (w ESP-IDF 6
zastąpił usunięty `wifi_provisioning`). To wymiana kluczy z kodem z naklejki
i szyfrowanie bez pisania własnej kryptografii. Do sprawdzenia w spike'u na początku etapu 5:
własne punkty końcowe (konto właściciela, stan robota), biblioteka dla React Native,
zużycie RAM razem z WiFi i TLS.

## 7. Znane ograniczenie: zmiana właściciela

Reset czyści robota, ale poprzedni właściciel ma w telefonie działające konto. Przed
odsprzedażą używanych robotów trzeba je wymieniać przy resecie, a to wymaga małej
usługi na serwerze. Do pierwszych klientów wystarczy ręczna zmiana hasła na brokerze.

## 8. Kolejność prac

1. **Numer zamiast `robot1`:** temat bazowy, login i `client_id` z NVS, w firmware,
   `core`, ACL, OTA i Telegrafie.
2. **Partycja `factory`** i skrypt produkcyjny.
3. **Migracja obecnego robota:** wydanie, które zapisuje do NVS WiFi, przez które
   właśnie działa. Dopiero następne usuwa wartości wkompilowane, inaczej robot
   straci sieć po aktualizacji.
4. **Przycisk, dioda, reset.** Nie zależy od BLE.
5. **BLE** i stany z punktu 3, głowica przez UART.
6. **Apka:** ekrany pierwszego uruchomienia.

Próby deweloperskie (broker na Macu) zostają za opcją w `menuconfig`, wyłączoną
w wydaniach.
