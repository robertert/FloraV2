# Apka Flora na iPhone'a: projekt funkcjonalny

Etap 4 (MQTT) i 6 (BLE) z [`PLAN_PANELU.md`](PLAN_PANELU.md). Projekt zatwierdzony
22.12.2026. Gotowe są kroki 1-3 i 5 z rozdziału 7 (`ui/apps/mobile`).

Makieta: https://claude.ai/artifact/HY7Svf1y7frWtAkotjegfY (prywatna)

## 1. Do czego służy

Apka odpowiada na trzy sytuacje, w których komputera nie ma pod ręką:

1. **"Co u robota?"** Rzut oka, kilka sekund: czy wszystko gra, a jeśli nie, co zrobić.
2. **"Przestaw go."** Stoję obok robota w ogrodzie, w słońcu, jedną ręką.
3. **"Nie ma sieci albo zmieniło się WiFi."** Konfiguracja bez laptopa.

Panel WWW zostaje do reszty. **Poza apką:** strojenie PID, kalibracje, progi
`config_*`, wykresy, surowe tematy i logi, dowolna komenda, mapa palików (edycja).

## 2. Zasady

- **STOP jest zawsze na ekranie**, na każdej zakładce, w tym samym miejscu.
- **Jazda tylko z palcem na przycisku.** Puszczenie = stop. Panel ma przełącznik,
  ale na telefonie palec łatwo zdjąć i odwrócić wzrok.
- **Nic nie udaje świeżych danych.** Stare wartości są wygaszone i mają wiek.
- **Uwaga zawsze z akcją.** "Utyk koła" ma obok przycisk "Kasuj utyk".
- **Komenda ma trzy stany:** wysłana, potwierdzona (`ack`), odrzucona z powodem
  po ludzku. Brak `ack` przez 3 s = "robot nie odpowiedział".
- Czytelność w słońcu: jasny motyw domyślnie, ciemny za ustawieniem systemu.
  Przyciski min. 44 pt, w jeździe ok. 84 pt. Kolor nigdy nie jest jedynym sygnałem.

## 3. Nawigacja

Trzy zakładki: **Robot**, **Jazda**, **Ustawienia**. Nad nimi stały pasek:
co robi robot + STOP. Z Robota wchodzi się w Podlewanie i Mapę, z Ustawień w Sieć.

## 4. Ekrany

### Pierwsze uruchomienie (etap 6)
Klient podaje tylko WiFi, resztę robot ma od produkcji. Zasady, stany i reset:
[`PIERWSZE_URUCHOMIENIE.md`](PIERWSZE_URUCHOMIENIE.md).

1. **Powitanie:** "Dodaj robota".
2. **Kod robota:** skan naklejki albo wpisanie ręczne.
3. **WiFi:** lista sieci widzianych przez robota, hasło.
4. **Łączenie:** kroki na żywo. Błąd mówi, co poprawić (np. złe hasło) i wraca
   do właściwego kroku z zachowaną siecią.
5. **Gotowe:** robot przypisany do telefonu, automatyka wyłączona do czasu,
   aż klient ją włączy.

### Tryb serwisowy
Adres serwera, login, hasło (`expo-secure-store`). Jedyna droga w etapie 4, przed
BLE; potem ukryta pod Powitaniem, dla serwisu.
Złe hasło: komunikat, bez ponawiania (tak działa `core`).

### Robot
| Element | Źródło |
|---|---|
| Co robi, stan ogólny | `activityTile`, `alerts` z `core` |
| Gleba, woda, bateria, pogoda | `soilTile`, `waterTile`, `batteryTile`, `weatherTile` |
| Wejścia: Podlej, Mapa | - |

Bateria to napięcie i tryb energii, **bez procentów**: stanu naładowania robot nie zna
(P-02 odłożone). Warianty: *wszystko gra*, *wymaga uwagi* (lista z akcjami),
*offline* (wygaszone dane, ostatni kontakt).

Akcje przy uwagach: utyk `cmd/stall_clear`, awaria podlewania `cmd/water reset`,
awaria misji `cmd/mission reset`, maszt wyłączony `cmd/mast on`. Pusty zbiornik,
kompas i strażnik mają tylko wskazówkę.

### Podlewanie
Gleba i próg, ile dziś z limitu, automatyka wł./wył. (`water_en`), ręczna porcja
`cmd/pump "ml <n>"`. Porcja nie dłuższa niż 10 s pracy pompki (`HUB_PUMP_MAX_RUN_MS`),
następna po minucie: apka liczy maksimum z `pump_ml_s` i pokazuje odliczanie.
Bez kalibracji pompki wybiera się sekundy, nie ml.

### Mapa
Robot, ślad, paliki, obszar roboczy (`MapModel` z `core`). Dotknięcie = cel,
"Jedź tu" = `cmd/goto`. Gdy `pilot_en = 0` albo napęd nie jest w trybie `pid`,
przycisk jest nieaktywny i mówi dlaczego. Tak samo przy utyku i celu bliżej niż
40 cm od granicy obszaru (`core/goto.ts`). Jazdę przerywa "Anuluj jazdę" albo STOP.
Jazda do punktu trwa dalej po wyjściu z apki: prowadzi ją robot, nie telefon.

### Jazda
- Cztery kierunki, przytrzymaj = jedź (`core/drive.ts`, powtórka co 300 ms).
- Prędkość: Wolno 20%, Normalnie 30%, Szybko 50% (`cmd/drive_power`).
- Podgląd przeszkód: sektory kamery oraz odległość z przodu i z tyłu (`tele/safety`).
- Strażnik blokuje kierunek: ten przycisk jest zablokowany i podpisany.
  Strażnik wyłączony: stałe ostrzeżenie "robot sam się nie zatrzyma".
- Stop także, gdy apka przestaje być `active` (już `inactive`), przy utracie dotyku
  i przy zmianie zakładki. Ekran nie gaśnie.
- **Bez analogowego joysticka:** `cmd/drive` zna tylko
  `fwd|back|left|right|stop`. Płynne skręcanie wymaga nowej komendy w firmware.

### Ustawienia
- **Automatyka:** strażnik, jazda do punktu, podlewanie, misja. Wyłączenie strażnika
  pyta o potwierdzenie. Misja wymaga strażnika i jazdy do punktu, apka to pilnuje.
- **Robot:** sieć WiFi, maszt, aktualizacja (`cmd/ota latest` z postępem), restart.
- **Telefon:** odłączenie robota i instrukcja resetu.

### Sieć WiFi robota
Nazwa i hasło, jedna operacja dla obu jednostek:

1. zapis w głowicy: `headcmd/config/wifi_ssid`, `wifi_pass`,
2. zapis w bryle: `cmd/config/wifi_ssid`, `wifi_pass`,
3. restart głowicy i bryły (dopiero gdy wszystkie zapisy mają `ack`),
4. czekanie na nowe raporty `net` i `headnet` (`flora_net.c`).

Raport mówi, w której sieci jednostka jest naprawdę i czemu nie w nowej
(`fail`). Złe dane nie odcinają robota: wraca do ostatniej działającej sieci
(`wifi_prev_*` w NVS). Gdy głowica jest offline, apka uprzedza, że zostanie w starej
sieci. Bez raportu (stare oprogramowanie) apka nie pozwala zmienić sieci. Sieci
otwarte nie są obsługiwane. Logika: `ui/packages/core/src/wifi.ts`.

### Reset robota
Instrukcja przycisku BOOT: 3 s = tryb konfiguracji, ponad 10 s = reset. Wejście z ekranu
offline i z Ustawień. Bez jazdy po BLE.

## 5. Co dokładnie robi STOP

`cmd/drive stop` zatrzymuje koła i kończy zadanie pilota, ale misja wznowi się po
60 s, a pompka pracuje dalej. Dlatego STOP w apce wysyła:

1. `cmd/drive stop`,
2. `cmd/mission stop`, tylko gdy misja jest włączona (wyłącza `mission_en`),
3. `cmd/pump off`,
4. `cmd/config/water_en 0`, tylko gdy trwa automatyczne podlewanie: inaczej
   automatyka zażąda następnej porcji.

Potem apka pisze, co wyłączyła, i daje "Włącz ponownie". Puszczenie przycisku jazdy
to zwykłe `cmd/drive stop`, bez reszty.

**Bez łączności STOP nie zadziała** i apka mówi to wprost. Jazda ręczna staje sama
po 1,5 s, ale pilot i misja jadą dalej. STOP w apce nie zastępuje wyłącznika na robocie.

## 6. Potrzebne zmiany w firmware

| Zmiana | Po co | Kiedy |
|---|---|---|
| nazwa sieci, do której robot faktycznie wszedł, np. `ssid` w `tele/sys` i `head/status` | dziś nie da się odróżnić "wszedł do nowej" od "wrócił do starej" | przed ekranem Sieć |
| numer seryjny zamiast `robot1`, BLE, przycisk, `FLORA_MSG_NET_CFG` | pierwsze uruchomienie, patrz `PIERWSZE_URUCHOMIENIE.md` | etap 5 |
| `cmd/drive` z wartościami lewo/prawo | joystick | opcjonalnie |

## 7. Kolejność

1. Tryb serwisowy, Robot, STOP. 2. Jazda. 3. Podlewanie i Ustawienia. 4. Sieć WiFi.
5. Mapa. 6. Pierwsze uruchomienie po BLE (po etapie 5).

Później, poza tym projektem: powiadomienia push (wymagają usługi na serwerze,
dziś backendu nie ma), widżet, Apple Watch.

## 8. Skąd wzorce

- **Tesla:** pojazd jako bohater ekranu, stan i kilka szybkich akcji pod nim.
- **Husqvarna Automower Connect:** robot ogrodowy sprowadzony do stanu i kilku prostych komend.
- **DJI Fly:** parametry widoczne przez cały czas sterowania, ostrzeżenie w obrazie, nie w menu.
- **Apple Dom / iOS 26:** pływający pasek zakładek i pasek stanu nad nim (jak odtwarzacz w Muzyce).
