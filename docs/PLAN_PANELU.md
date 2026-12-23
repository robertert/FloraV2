# Plan: panel jako aplikacja + apka na iPhone'a

## Kontekst

Panel to dzis jeden plik `tools/dashboard/index.html` (~1900 linii po dodaniu
widoku ogolnego): bez typow, z powielonym HTML kart, recznymi wykresami
i bez testow. Caddy serwuje go statycznie pod `/panel/` (obraz
`tools/server/images/caddy/Dockerfile`), a przegladarka laczy sie z brokerem
po WSS (`/mqtt`). Uzytkownik chce:
1. pelnoprawnego panelu sterowania zamiast pojedynczego pliku,
2. sterowania z telefonu,
3. prostej apki na telefon m.in. do konfiguracji WiFi (takze gdy robot nie ma sieci).

Decyzje uzytkownika:
- **jedna natywna apka** (React Native / Expo): status, jazda, konfiguracja;
  panel WWW zostaje pelnym narzedziem na komputer,
- **tylko iPhone** (TestFlight, konto Apple Developer jest),
- **BLE tylko do konfiguracji i statusu** (bez jazdy po BLE).

Ograniczenie: Safari na iOS nie ma Web Bluetooth, wiec BLE wymaga natywnej apki.
Backend nadal niepotrzebny: panel i apka gadaja z brokerem wprost.

## Architektura docelowa

Nowy katalog `ui/` (npm workspaces):

```
ui/
  package.json              workspaces: packages/*, apps/*
  packages/core/            czysty TypeScript, bez DOM i bez React Native
    topics.ts               typy payloadow (TelePower, TeleDrive, HeadAttitude...)
                            na podstawie formatow z hub/main/hub_telemetry.c,
                            hub_pilot.c, hub_mission.c, hub_water.c, hub_power.c, hub_safety.c
    labels.ts               tlumaczenia stanow (PILOT_PL, MISSION_PL, WATER_PL, ENERGY_PL)
    connection.ts           mqtt.js: polacz, subskrybuj <base>/#, send(cmd), sendHead(cmd)
    store.ts                zustand (vanilla): ostatnie dane, lastSeen, bufory serii
    freshness.ts            limity "live" (LIVE_LIMIT_S), wiek danych
    alerts.ts               lista uwag (dzisiejsze ovAlerts)
    drive.ts                dead-man: powtarzanie cmd/drive co 300 ms (DRIVE_HOLD_MS 1500 w hub_remote.c)
    map.ts                  przeksztalcenia m2s/s2m, fit, warianty EKF
  apps/panel/               Vite + React + TS, react-router, uPlot
  apps/mobile/              Expo (dev build) + react-native-ble-plx
```

Z `core` korzystaja oba klienty, wiec nowe pole w telemetrii dopisuje sie raz.
Ekrany sa osobne (React DOM vs React Native), logika wspolna.

## Etapy

### Etap 0: przygotowanie
- Zostawic obecne zmiany w `tools/dashboard/index.html` (widok ogolny, poprawka
  pigulki `tele/water`) jako dzialajacy panel na czas migracji.
- Zapisac ten plan w repo jako `docs/PLAN_PANELU.md` i dopisac pozycje do `docs/TODO.md`.

### Etap 1: core + szkielet panelu + widok ogolny - ZROBIONE (20.12.2026)

Stan: `ui/` (opis uruchomienia w `ui/README.md`). Rdzen z 21 testami, panel
z widokiem ogolnym (kafelki, mapa, uwagi), sterowaniem bocznym i tymczasowym
widokiem szczegolowym (wszystkie tematy jako surowe karty + pelna mapa).
Dodatkowo symulator robota (`npm run fake`) na osobnym brokerze. Sprawdzone
na symulatorze w Chrome (komputer i 390 px), nie na prawdziwym robocie.
- `ui/packages/core`: wszystko z listy wyzej, przeniesione z logiki
  `tools/dashboard/index.html` (onMessage, statusStrip, updateAges, mapMsg, ovRender, ovAlerts).
- `ui/apps/panel`: logowanie (z `PasswordCredential` jak dzis), naglowek z pigulkami,
  przelacznik Ogolny/Szczegolowy, widok ogolny (kafelki, mapa, uwagi), boczne sterowanie.
- Mapa jako komponent `<RobotMap>` na canvasie, logika z `core/map.ts`.
- Testy vitest dla `core`: alerts, labels, map, sklejanie `tele/water` z dwoch zrodel.

### Etap 2: przeniesienie zakladek szczegolowych - ZROBIONE (20.12.2026)

Stan: zakladki Jazda, Mapa, Automatyka (nowa: przyciski awaryjne, przelaczniki
`config_auto`, straznik/pilot/misja/podlewanie/energia, edytowalne grupy
`config_guard|pilot|water|seek|energy|spool`), Bryla, Glowica, Kalibracje,
Serwis, Logi i Tematy (wszystko surowo). Komendy ruszajace robotem
(mag_cal auto, level_cal auto, track_cal, wheel_cal go) wymagaja podwojnego
klikniecia. Obraz caddy buduje panel (z testami rdzenia) i serwuje go pod
`/panel2/` obok starego `/panel/`. Sprawdzone na symulatorze i lokalnym
obrazie, nie na robocie ani na serwerze.

- Kolejno: Jazda (dalmierze), Mapa (warianty, skan, czyszczenie sladu), Bryla,
  Glowica, Kalibracje (PID, mag, poziom, pompka, INA), Serwis (config, cmd, OTA z
  podwojnym kliknieciem), Logi (robot + surowe).
- Wspolne komponenty: `Card` (live/state, wiek, wygaszanie), `Kv`, `Sparkline` (uPlot),
  `ArmedButton`.
- Nowe karty, ktorych stary panel nie ma (z dawnej pozycji "Panel z telefonu"
  w `TODO.md`): `tele/safety`, `tele/pilot`, `tele/water` (podlewanie),
  `tele/mission`, `tele/energy`, z przelacznikami `guard_en`, `pilot_en`,
  `water_en`, `mission_en`, `sleep_en`; przyciski awaryjne (STOP,
  `cmd/mission stop`, `cmd/water reset`).
- Do konca etapu stary panel dziala rownolegle (nowy pod `/panel2/`).

### Etap 3: przelaczenie wdrozenia - ZROBIONE (22.12.2026)

Stan: obraz caddy serwuje nowy panel pod `/panel/`, `/panel2/` zdjete
(nigdy nie bylo na serwerze), `tools/dashboard/index.html` usuniety
(`tools/dashboard/mosquitto.conf` zostaje - lokalny broker). Dokumentacja:
PRZEWODNIK, ARCHITEKTURA 13.1 i drzewo katalogow, README. Na serwer trafi
z nastepnym tagiem `server-v*`.

- `tools/server/images/caddy/Dockerfile`: etap `node` juz buduje panel (etap 2);
  zostaje przestawic `dist/` z `/srv/panel2/` na `/srv/panel/` i zdjac `/panel2/` z Caddyfile.
- CI (`.github/workflows/server.yml`) buduje obrazy przy tagu `server-v*`, bez filtra sciezek - nic do zmiany.
- Usunac `tools/dashboard/index.html` (zostaje `mosquitto.conf`), zaktualizowac
  `docs/PRZEWODNIK.md` (uruchomienie lokalne: `npm run dev`), `docs/ARCHITEKTURA.md` 13.1, `README.md`.

### Etap 4: apka iPhone przez MQTT
- Projekt funkcjonalny i makieta: [`APKA_PROJEKT.md`](APKA_PROJEKT.md) (zatwierdzone 22.12.2026).
- `ui/apps/mobile` (Expo, dev build, EAS -> TestFlight).
- Tryb serwisowy, Robot, STOP, Jazda, Podlewanie, Ustawienia, Mapa - ZROBIONE (22.12.2026),
  sprawdzone w symulatorze iPhone'a z udawanym robotem. Build 0.1.0 (4) na EAS gotowy
  (`npm run testflight`, opis w `ui/README.md`).
- Siec WiFi robota z apki - ZROBIONE (23.12.2026) z firmware (`flora_net.c`: raport,
  powrot do poprzedniej sieci). Sprawdzone testem hostowym i w symulatorze, nie na plytce.
- Zostaje: proba z prawdziwym robotem, w tym zmiana WiFi.
- Apka jest POZA npm workspaces (wlasny `package-lock.json`): Expo wymaga dokladnie
  swojej wersji Reacta. Wspolny kod bierze ze zrodel `packages/core` (`metro.config.js`).
- Spike mqtt.js w React Native - ZROBIONE (22.12.2026), dziala bez polyfilli
  i bez zmian w `core`: mqtt.js 5.18, Expo SDK 58, RN 0.88, Hermes, symulator
  iPhone 17. Sprawdzone: `ws`, `wss` z loginem, zle haslo (blad, bez ponawiania),
  telemetria, UTF-8, komenda z ack, dead-man, powrot po restarcie brokera (ok. 2 s).
  Stop jazdy podpiac pod `AppState` rozne od `active` (juz `inactive`, nie dopiero
  `background`). Do sprawdzenia na prawdziwym iPhonie: polaczenie po dluzszym
  uspieniu i zmianie sieci WiFi/LTE, prawdziwy serwer.
- Ekrany: Polaczenie (broker, login; haslo w `expo-secure-store`), Status (kafelki
  i uwagi z `core`, przyciski awaryjne jak w panelu), Jazda (joystick dotykowy
  albo przyciski z dead-manem z `core/drive.ts`, STOP zawsze
  widoczny, stop przy zejsciu apki w tlo), Ustawienia robota (WiFi/broker przez
  `cmd/config/wifi_ssid`, `wifi_pass`, `mqtt_uri`... obslugiwane w `hub/main/hub_config.c`).

### Etap 5: firmware, BLE na bryle i siec glowicy
- **Zmiana zalozen (22.12.2026):** docelowo robota uruchamia klient, wiec podaje tylko
  WiFi, bez wkompilowanej sieci i bez wspolnego loginu `robot1`. Stany, przycisk resetu,
  dane z produkcji i kolejnosc prac: [`PIERWSZE_URUCHOMIENIE.md`](PIERWSZE_URUCHOMIENIE.md).
  Tam, gdzie punkty nizej mowia inaczej, wazniejszy jest tamten dokument.
- `hub/main/hub_ble.c` (NimBLE; partycje ota_0/ota_1 po 3 MB maja juz zapas na BLE,
  `hub/partitions.csv`). Wlaczane, gdy brak WiFi/brokera dluzej niz N s
  oraz przez pierwsze minuty po starcie.
- Serwis GATT:
  - `status` (read/notify): JSON jak skrot `tele/power` + `tele/energy` + stan WiFi
    (laczy/polaczony/zle haslo/brak AP) + wersja,
  - `config` (write): `klucz=wartosc`, przekazywane do `hub_config_set()`
    (ta sama walidacja co MQTT), plus `reboot`,
  - `ack` (notify): wynik jak `ack/<cmd>`,
  - `wifi_scan` (read): lista widocznych SSID z sila sygnalu.
- Bezpieczenstwo: LE Secure Connections z bondingiem; parowanie tylko w oknie
  (pierwsze minuty po starcie albo po komendzie), poza nim tylko sparowane telefony.
  Haslo WiFi nigdy nie wraca w `status` ani w logach (jak dzis w `on_cmd`).
- Glowica: dzis dostaje WiFi tylko przez `headcmd/config/*` (`node/main/head_remote.c`),
  wiec bez sieci nie da sie jej skonfigurowac. Nowa wiadomosc UART
  `FLORA_MSG_NET_CFG` (bryla -> glowica: ssid, haslo) w
  `components/flora_msgs/include/flora_msgs.h`, wysylana po zmianie WiFi bryly.
  Podbicie `FLORA_MSGS_VERSION` dopiero po wejsciu obecnych, niezacommitowanych zmian kontraktu v5.

### Etap 6: tryb BLE w apce
- Ekran "Robot w poblizu": skan, parowanie, status, wybor sieci z `wifi_scan`, haslo,
  zapis, podglad laczenia przez notify `status`; po polaczeniu z brokerem apka
  przechodzi na MQTT.

## Weryfikacja

- Etap 1-2: `npm test -w packages/core`; `npm run dev -w apps/panel` z robotem na
  lokalnym brokerze (`mosquitto -c tools/dashboard/mosquitto.conf`); porownanie
  karta po karcie ze starym panelem otwartym obok; kafelki gasna po wylaczeniu masztu.
- Etap 3: `docker compose -f tools/server/docker-compose.build.yml build caddy`,
  start lokalnie z `DOMAIN=localhost`, panel pod `https://localhost/panel/` laczy sie po `/mqtt`.
- Etap 4: build w Expo dev client na iPhonie; jazda z dead-manem (zamkniecie apki
  w trakcie jazdy = robot staje w <= 1,5 s), zmiana `wifi_ssid` widoczna w `config`.
- Etap 5: test GATT z nRF Connect przed apka; zle haslo WiFi -> status "zle haslo",
  robot wraca do ustawien wkompilowanych jak dzis; glowica laczy sie po `FLORA_MSG_NET_CFG`;
  host testy kontraktu (`tools/host_tests.sh`).
- Etap 6: robot bez sieci -> apka znajduje go po BLE, ustawia WiFi, robot pojawia sie na brokerze.
