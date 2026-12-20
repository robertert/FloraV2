# ui - panel WWW i (docelowo) apka na iPhone'a

Plan i etapy: [`docs/PLAN_PANELU.md`](../docs/PLAN_PANELU.md).

```
packages/core/   wspolny rdzen TS: typy tematow MQTT, store, mapa, kafelki, uwagi, dead-man jazdy
apps/panel/      panel WWW (Vite + React)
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

## Bez robota: symulator

```sh
mosquitto -c tools/mosquitto-sim.conf    # terminal 1, z katalogu ui/
npm run fake                             # terminal 2
npm run dev                              # terminal 3
```

W panelu: adres `ws://localhost:19001`, prefiks `sim/robot1` (w trybie dev
mozna tez otworzyc `http://localhost:5173/?url=ws://localhost:19001&base=sim/robot1`).

Symulator ma **wlasne porty i prefiks** celowo: lokalny telegraf
(`tools/telemetry/telegraf.conf`) subskrybuje `flora/+/tele/#` z
`localhost:1883`, wiec udawane dane na zwyklym brokerze trafilyby do InfluxDB.
Prefiks `flora/...` symulator odrzuca.
