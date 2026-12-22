import {
  STALL_PL, agoText, alerts, batteryTile, isFresh, label, silentStreams, soilTile, waterTile, weatherTile,
  type Alert, type AlertId, type Tile,
} from "@flora/core";
import { router } from "expo-router";
import type { ReactNode } from "react";
import { Image, View } from "react-native";
import { activity, isOnline, useSnapshot } from "../../../flora";
import { Icon } from "../../../icons";
import { useTheme } from "../../../theme";
import { Btn, Card, Screen, Title, Txt, cap, comma, useCommand } from "../../../ui";

const ROBOT = require("../../../../assets/robot.png") as number;

/** Uwaga -> naglowek, wskazowka i przycisk. Bez wpisu zostaje sam tekst z core. */
const HELP: Partial<Record<AlertId, { title: string; hint?: string; action?: [label: string, cmd: string, payload: string] }>> = {
  stall: { title: "Utyk koła", action: ["Kasuj utyk", "stall_clear", "1"] },
  tank: { title: "Zbiornik pusty", hint: "Dolej wody, uwaga zniknie sama." },
  water: { title: "Podlewanie zablokowane", action: ["Odblokuj", "water", "reset"] },
  mission: { title: "Awaria misji", action: ["Wznów", "mission", "reset"] },
  mast: { title: "Maszt wyłączony", hint: "Brak pogody, kursu i kamery.", action: ["Włącz", "mast", "on"] },
};

function AlertRow({ a, stall }: { a: Alert; stall?: string }) {
  const c = useTheme();
  const { busy, run } = useCommand();
  const h = HELP[a.id];
  const bad = a.level === "bad";
  const color = bad ? c.red : c.orange;
  const hint = a.id === "stall" ? cap(label(STALL_PL, stall)) + ". Odsuń przeszkodę." : h?.hint ?? (h ? cap(a.text) : undefined);
  return (
    <View style={{ flexDirection: "row", alignItems: "center", gap: 12, padding: 12, borderRadius: 18,
                   backgroundColor: bad ? c.redTint : c.orangeTint }}>
      <Icon name="warn" color={color} />
      <View style={{ flex: 1 }}>
        <Txt weight="600" color={color}>{h?.title ?? cap(a.text)}</Txt>
        {hint ? <Txt size={14}>{hint}</Txt> : null}
      </View>
      {h?.action ? <Btn small kind={bad ? "dangerFill" : "warnFill"} label={h.action[0]} busy={busy}
                        onPress={() => void run(h.action![1], h.action![2])} /> : null}
    </View>
  );
}

function Cell({ name, tile, topic, seen: all, now, online, edge, children }: {
  name: string; tile: Tile; topic: string; seen: Record<string, number>; now: number; online: boolean; edge: [right: boolean, bottom: boolean]; children?: ReactNode;
}) {
  const c = useTheme();
  const t = all[topic];
  const age = t === undefined ? null : (now - t) / 1000;
  const stale = !online || !isFresh(all, topic, now);
  const color = stale ? c.muted : tile.level === "bad" ? c.red : tile.level === "warn" ? c.orange : c.ink;
  const sub = age === null ? "brak danych" : stale ? "sprzed " + agoText(age) : tile.sub[0];
  return (
    <View accessible style={{ flex: 1, paddingHorizontal: 16, paddingVertical: 13, gap: 2, borderColor: c.line,
                              borderRightWidth: edge[0] ? 1 : 0, borderBottomWidth: edge[1] ? 1 : 0 }}>
      <Txt size={14} color={c.muted}>{name}</Txt>
      <Txt size={26} weight="700" color={color} lines={1}>
        {tile.big === null ? "-" : cap(comma(tile.big))}
        {tile.unit ? <Txt size={16} weight="600" color={color}>{" " + tile.unit}</Txt> : null}
      </Txt>
      {children}
      {sub ? <Txt size={13} color={c.muted} lines={2}>{comma(sub)}</Txt> : null}
    </View>
  );
}

export default function Robot() {
  const c = useTheme();
  const s = useSnapshot();
  const d = s.data;
  const connected = s.conn === "connected";
  const online = isOnline(s);
  const act = activity(s);
  const soil = soilTile(d);
  const water = waterTile(d);
  if (water.big === "zbiornik pusty") water.big = "pusto";
  const mastOff = d["tele/mast"]?.on === false;
  /* Bez zasilania glowica milczy zawsze - jedna uwaga zamiast trzech. */
  const seen = mastOff ? Object.fromEntries(Object.entries(s.lastSeen).filter(([k]) => !k.startsWith("head/"))) : s.lastSeen;
  const list = online
    ? alerts({ data: d, connected, status: s.status, silent: silentStreams(seen, s.now) }).filter((a) => !(mastOff && a.id === "uart"))
    : [];
  const last = Math.max(0, ...Object.entries(s.lastSeen).filter(([k]) => k.startsWith("tele/")).map(([, t]) => t));
  const auto = d["config_auto"];
  const live = online ? ["na żywo", c.green] : connected ? ["offline", c.red] : ["łączę", c.orange];
  const big = online ? cap(act.big) : connected ? "Brak kontaktu" : "Łączę z serwerem";
  const sub = online
    ? act.sub.length ? cap(comma(act.sub.join(", "))) : auto ? "Strażnik " + (auto.guard_en ? "włączony" : "wyłączony") : ""
    : connected ? (last ? "Ostatnie dane sprzed " + agoText((s.now - last) / 1000) + ". " : "") + "Telefon jest połączony z serwerem."
    : s.connError || "Sprawdź internet w telefonie.";

  return (
    <Screen>
      <Title right={
        <View style={{ flexDirection: "row", alignItems: "center", gap: 7 }}>
          <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: live[1] }} />
          <Txt size={14} weight="500" color={live[1]}>{live[0]}</Txt>
        </View>}>Flora</Title>

      <View style={{ flexDirection: "row", alignItems: "center", minHeight: list.length ? 96 : 200, gap: 8 }}>
        <View style={{ flex: 1, gap: 8 }}>
          <Txt size={list.length || !online ? 30 : 36} weight="700">{big}</Txt>
          {sub ? <Txt color={c.muted}>{sub}</Txt> : null}
          {online && !list.length ? (
            <View style={{ flexDirection: "row", alignItems: "center", gap: 6 }}>
              <Icon name="ok" size={20} width={2.5} color={c.green} />
              <Txt size={15} weight="600" color={c.green}>Wszystko gra</Txt>
            </View>) : null}
        </View>
        <Image source={ROBOT} resizeMode="contain" accessibilityLabel="Robot Flora"
               style={{ width: list.length ? 82 : 164, height: list.length ? 96 : 192, opacity: online ? 1 : 0.4 }} />
      </View>

      {list.length ? <View style={{ gap: 8 }}>{list.map((a) => <AlertRow key={a.id} a={a} stall={d["tele/drive"]?.stall} />)}</View> : null}
      {connected && !online ? (
        <Card><Txt size={15}>Robot mógł stracić WiFi, rozładować się albo zasnąć. Wróci tu sam, gdy tylko się połączy.</Txt></Card>) : null}

      <Card style={{ padding: 0 }}>
        <View style={{ flexDirection: "row" }}>
          <Cell name="Gleba" tile={soil} topic="tele/soil" seen={s.lastSeen} now={s.now} online={online} edge={[true, true]}>
            {soil.pct !== null ? (
              <View style={{ height: 6, borderRadius: 3, backgroundColor: c.line, marginVertical: 3 }}>
                <View style={{ width: `${soil.pct}%`, height: 6, borderRadius: 3, backgroundColor: c.blue }} />
              </View>) : null}
          </Cell>
          <Cell name="Woda" tile={water} topic="tele/water" seen={s.lastSeen} now={s.now} online={online} edge={[false, true]} />
        </View>
        <View style={{ flexDirection: "row" }}>
          <Cell name="Bateria" tile={batteryTile(d)} topic="tele/power" seen={s.lastSeen} now={s.now} online={online} edge={[true, false]} />
          <Cell name="Pogoda" tile={weatherTile(d)} topic="head/weather" seen={s.lastSeen} now={s.now} online={online} edge={[false, false]} />
        </View>
      </Card>
      <View style={{ flexDirection: "row", gap: 10 }}>
        <Btn kind="tint" style={{ flex: 1 }} label="Podlewanie" icon={<Icon name="drop" color={c.green} />} onPress={() => router.push("/podlewanie")} />
        <Btn kind="tint" style={{ flex: 1 }} label="Mapa" icon={<Icon name="map" color={c.green} />} onPress={() => router.push("/mapa")} />
      </View>
    </Screen>
  );
}
