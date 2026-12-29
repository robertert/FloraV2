/** Paliki ze znacznikami: zapis z tego, co widzi robot, albo z tasmy mierniczej. */
import { distText, type Pt } from "@flora/core";
import { useRef, useState } from "react";
import { Alert, View } from "react-native";
import { flora, isOnline, useSnapshot } from "../../../flora";
import { useTheme } from "../../../theme";
import { BackTitle, Btn, Card, Field, Group, Row, Screen, Txt, comma, useCommand } from "../../../ui";

const CODES = {
  ESP_ERR_NO_MEM: "mapa jest pełna, robot pamięta 16 palików",
  ESP_ERR_INVALID_ARG: "nieprawidłowy numer albo pozycja",
  ESP_ERR_INVALID_STATE: "robot nie zna jeszcze swojej pozycji",
};
/** Pojedynczy odczyt odleglosci skacze, wiec liczy sie srednia z postoju. */
const AVG_MS = 3000, AVG_MIN = 5, STILL_MM = 20;
const pos = (p: Pt) => comma(`${(Math.abs(p.x) / 1000).toFixed(2)} m w ${p.x < 0 ? "tył" : "przód"}, ${(Math.abs(p.y) / 1000).toFixed(2)} m w ${p.y < 0 ? "prawo" : "lewo"}`);
const num = (s: string) => (s.trim() ? Number(s.trim().replace(",", ".")) : NaN);

export default function Paliki() {
  const c = useTheme();
  const s = useSnapshot(250);
  const { busy, run } = useCommand();
  const online = isOnline(s);
  const m = flora.map, saved = m.tags;
  const [id, setId] = useState(""), [x, setX] = useState(""), [y, setY] = useState("");

  const log = useRef<{ at: number; seenAt: number; robot: Pt; tags: Record<string, Pt> }[]>([]).current;
  const pose = m.pose["tele/pose"];
  if (online && pose && m.seenAt !== log[log.length - 1]?.seenAt) {
    log.push({ at: s.now, seenAt: m.seenAt, robot: { x: pose.x_mm, y: pose.y_mm },
               tags: Object.fromEntries(m.seenRays(s.now).map((r) => [String(r.id), r.to])) });
  }
  while (log.length && (s.now - log[0]!.at > AVG_MS || !online)) log.shift();
  const still = !!pose && log.every((q) => Math.hypot(q.robot.x - pose.x_mm, q.robot.y - pose.y_mm) < STILL_MM);
  const seen = [...new Set(log.flatMap((q) => Object.keys(q.tags)))].sort((a, b) => Number(a) - Number(b)).map((k) => {
    const p = log.flatMap((q) => (q.tags[k] ? [q.tags[k]] : []));
    return { id: k, n: p.length, at: { x: p.reduce((a, q) => a + q.x, 0) / p.length, y: p.reduce((a, q) => a + q.y, 0) / p.length } };
  });
  const fresh = seen.filter((t) => !saved[t.id]);

  const save = async (k: string, p: Pt) => (await run("tag", `${k} ${Math.round(p.x)} ${Math.round(p.y)}`, CODES)).ok;
  const remove = (k: string) => Alert.alert("Usunąć palik " + k + "?", "Robot przestanie się według niego ustawiać. Zmieni się też obszar roboczy liczony z palików.", [
    { text: "Anuluj", style: "cancel" }, { text: "Usuń", style: "destructive", onPress: () => void run("tag", k + " -", CODES) }]);
  const manual = { id: num(id), x: num(x) * 1000, y: num(y) * 1000 };
  const valid = Number.isInteger(manual.id) && manual.id >= 0 && manual.id <= 586 && Number.isFinite(manual.x) && Number.isFinite(manual.y);
  const addManual = async () => {
    const go = async () => { if (await save(String(manual.id), manual)) { setId(""); setX(""); setY(""); } };
    if (!saved[manual.id]) { await go(); return; }
    Alert.alert("Przenieść palik " + manual.id + "?", "Ten numer jest już zapisany.", [
      { text: "Anuluj", style: "cancel" }, { text: "Przenieś", onPress: () => void go() }]);
  };

  const ids = Object.keys(saved).sort((a, b) => Number(a) - Number(b));
  return (
    <Screen>
      <BackTitle>Paliki</BackTitle>
      <Card style={{ gap: 10 }}>
        <Txt size={20} weight="700">Widzi teraz</Txt>
        {!online ? <Txt color={c.orange}>Robot jest offline.</Txt>
          : fresh.length ? fresh.map((t) => (
            <View key={t.id} style={{ flexDirection: "row", alignItems: "center", gap: 10 }}>
              <View style={{ flex: 1 }}>
                <Txt weight="600">Palik {t.id}</Txt>
                <Txt size={14} color={c.muted}>{pose ? comma(distText(Math.hypot(t.at.x - pose.x_mm, t.at.y - pose.y_mm))) + " od robota" : ""}</Txt>
              </View>
              <Btn small label={t.n >= AVG_MIN && still ? "Zapisz" : "Mierzę"} busy={busy} disabled={t.n < AVG_MIN || !still}
                   onPress={() => void save(t.id, t.at)} />
            </View>))
          : <Txt color={c.muted}>{seen.length ? "Wszystkie widoczne paliki są już zapisane." : "Ustaw robota przodem do palika, 1-2 m od niego, i poczekaj chwilę."}</Txt>}
        {fresh.length && !still ? <Txt size={14} color={c.orange}>Zatrzymaj robota, żeby zmierzyć palik.</Txt> : null}
      </Card>
      <Group title="Zapisane">
        {ids.length ? ids.map((k, i) => (
          <Row key={k} title={"Palik " + k} sub={pos(saved[k]!)} last={i === ids.length - 1}>
            <Btn small kind="danger" label="Usuń" disabled={!online || busy} onPress={() => remove(k)} />
          </Row>)) : <Row title="Jeszcze żadnego" last />}
      </Group>
      <Card style={{ gap: 12 }}>
        <Txt size={20} weight="700">Wpisz ręcznie</Txt>
        <Txt size={15} color={c.muted}>Odległość od punktu zero mapy. W prawo wpisz z minusem.</Txt>
        <View style={{ flexDirection: "row", gap: 10 }}>
          <View style={{ flex: 1 }}><Field label="Numer" value={id} onChangeText={setId} keyboardType="number-pad" /></View>
          <View style={{ flex: 1 }}><Field label="W przód, m" value={x} onChangeText={setX} keyboardType="numbers-and-punctuation" /></View>
          <View style={{ flex: 1 }}><Field label="W lewo, m" value={y} onChangeText={setY} keyboardType="numbers-and-punctuation" /></View>
        </View>
        <Btn kind="tint" label="Zapisz palik" busy={busy} disabled={!online || !valid} onPress={() => void addManual()} />
      </Card>
    </Screen>
  );
}
