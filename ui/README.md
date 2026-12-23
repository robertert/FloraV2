# ui - panel WWW i apka na iPhone'a

Co dalej: [`docs/TODO.md`](../docs/TODO.md), pierwsze uruchomienie u klienta.

```
packages/core/   wspolny rdzen TS: typy tematow MQTT, store, mapa, kafelki, uwagi, dead-man jazdy
apps/panel/      panel WWW (Vite + React)
apps/mobile/     apka na iPhone'a (Expo SDK 58), osobne node_modules
tools/           symulator robota do pracy bez sprzetu
```

## Uruchomienie

```sh
cd ui
npm install
npm test            # testy rdzenia (vitest)
npm run typecheck
npm run dev         # panel na http://localhost:5173, laczy sie z ws://localhost:9001
npm run build       # apps/panel/dist - statyczne pliki dla Caddy
```

Z prawdziwym robotem: broker jak dotad (`mosquitto -c tools/dashboard/mosquitto.conf`
z korzenia repo), panel sam laczy sie z `ws://<host>:9001`.

## Apka na iPhone'a

```sh
cd ui/apps/mobile
npm install
npm run ios         # symulator iPhone'a (Xcode)
npm start           # telefon: Expo Go dla SDK 58, kod QR z terminala
npm run typecheck   # osobno, bo apka jest poza workspaces
```

Logowanie jak w panelu. Bez robota: serwer `ws://localhost:19001` (na telefonie IP
Maca i `listener` w mosquitto-sim.conf bez 127.0.0.1), prefiks `sim/robot1`, pusty login.

Dodawanie robota przez Bluetooth dziala tylko na telefonie w apce z TestFlight:
Expo Go nie ma tego modulu, a symulator nie ma Bluetootha.

### TestFlight

```sh
cd ui/apps/mobile
npm run testflight  # buduje na serwerach EAS i wysyla do TestFlight
```

Pyta o logowanie Apple (platne konto Apple Developer). Numer buildu rosnie sam,
wersje (`version`) zmienia sie w `app.json`. Na serwery EAS idzie tylko to, co
przepuszcza `.easignore` w korzeniu repo: apka i `packages/core`, bez firmware.
Nowe zaleznosci dodawaj przez `npx expo install`, inaczej `npm ci` na serwerze
moze pasc na konflikcie wersji Reacta.

## Bez robota: symulator

```sh
mosquitto -c tools/mosquitto-sim.conf    # terminal 1, z katalogu ui/
npm run fake                             # terminal 2 (-- --stoi: stoi i czeka na komendy; haslo WiFi: dobrehaslo)
npm run dev                              # terminal 3
```

W panelu: adres `ws://localhost:19001`, prefiks `sim/robot1` (w trybie dev
mozna tez otworzyc `http://localhost:5173/?url=ws://localhost:19001&base=sim/robot1`).

Symulator ma **wlasne porty i prefiks** celowo: lokalny telegraf
(`tools/telemetry/telegraf.conf`) subskrybuje `flora/+/tele/#` z
`localhost:1883`, wiec udawane dane na zwyklym brokerze trafilyby do InfluxDB.
Prefiks `flora/...` symulator odrzuca.
