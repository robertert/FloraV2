import {
  compassPoint, distText, isFresh, sectorKind, type SectorKind,
} from "@flora/core";
import { useFocusEffect } from "expo-router";
import { useKeepAwake } from "expo-keep-awake";
import { useCallback, useEffect, useState } from "react";
import { Pressable, View } from "react-native";
import Svg, { Circle, Path, Rect } from "react-native-svg";
import { Arrows, Stick } from "../../DrivePad";
import { flora, isOnline, setDriveMode, useDriveMode, useSnapshot, type DriveMode } from "../../flora";
import { Icon, type IconName } from "../../icons";
import { useTheme } from "../../theme";
import { Screen, Title, Txt, comma } from "../../ui";

const SPEEDS = [["Wolno", 20], ["Normalnie", 30], ["Szybko", 50]] as const;
/** Na tyle sekund budzimy kamery; odswiezamy w polowie. */
const CAMS_S = 30;

/** Wachlarz kamery: dluzszy sektor = dalej do przeszkody, szary = nie wiadomo. */
function Fan({ cm, valid, fov }: { cm: number[]; valid: boolean; fov: number }) {
  const c = useTheme();
  const color: Record<SectorKind, string> = { unknown: c.line, clear: c.far, far: c.far, mid: c.mid, near: c.red };
  const cx = 110, cy = 150, r0 = 34;
  const p = (deg: number, r: number) => {
    const a = (deg * Math.PI) / 180;
    return `${(cx + r * Math.sin(a)).toFixed(1)} ${(cy - r * Math.cos(a)).toFixed(1)}`;
  };
  const w = fov / Math.max(1, cm.length);
  return (
    <Svg width={220} height={180} viewBox="0 0 220 180" accessibilityLabel="Podgląd przeszkód z kamery">
      {cm.map((v, i) => {
        const kind = sectorKind(v, valid);
        const r = kind === "unknown" ? 46 : 38 + (Math.min(v, 250) / 250) * 104;
        const a = -fov / 2 + i * w + 0.4, b = -fov / 2 + (i + 1) * w - 0.4;
        return <Path key={i} fill={color[kind]} d={`M${p(a, r0)}L${p(a, r)}A${r} ${r} 0 0 1 ${p(b, r)}L${p(b, r0)}Z`} />;
      })}
      <Rect x={92} y={126} width={36} height={46} rx={7} fill={c.ink} />
      <Rect x={97} y={146} width={26} height={20} rx={2} fill="#3E5C7D" />
      <Circle cx={110} cy={136} r={5} fill={c.far} />
    </Svg>
  );
}

function Value({ name, value, color, right }: { name: string; value: string; color?: string; right?: boolean }) {
  const c = useTheme();
  const textAlign = right ? "right" as const : "left" as const;
  return (
    <View accessible>
      <Txt size={13} color={c.muted} style={{ textAlign }}>{name}</Txt>
      <Txt size={22} weight="700" color={color} style={{ textAlign }}>{comma(value)}</Txt>
    </View>
  );
}

const MODES: [DriveMode, string, IconName][] = [["arrows", "Strzałki", "arrows"], ["stick", "Joystick", "stick"]];

function ModeSwitch({ mode }: { mode: DriveMode }) {
  const c = useTheme();
  return (
    <View accessibilityLabel="Sposób sterowania" style={{ flexDirection: "row", gap: 4, padding: 4, borderRadius: 18, backgroundColor: c.seg }}>
      {MODES.map(([k, name, icon]) => (
        <Pressable key={k} accessibilityRole="radio" accessibilityLabel={name} accessibilityState={{ selected: mode === k }}
                   onPress={() => { if (mode !== k) setDriveMode(k); }} hitSlop={4}
                   style={{ width: 52, height: 38, borderRadius: 14, alignItems: "center", justifyContent: "center",
                            backgroundColor: mode === k ? c.card : "transparent" }}>
          <Icon name={icon} size={24} color={mode === k ? c.green : c.muted} />
        </Pressable>))}
    </View>
  );
}

export default function Jazda() {
  useKeepAwake();
  const c = useTheme();
  const s = useSnapshot(200);
  const mode = useDriveMode();
  const [old, setOld] = useState(false);
  const [power, setPower] = useState(30);
  const d = s.data;
  const online = isOnline(s);
  /* Offline = zadna odleglosc nie jest aktualna, chocby przyszla sekunde temu. */
  const fresh = (t: string) => online && isFresh(s.lastSeen, t, s.now);
  const sf = fresh("tele/safety") ? d["tele/safety"] : undefined;
  const ob = fresh("head/obstacles") ? d["head/obstacles"] : undefined;
  const at = fresh("head/attitude") ? d["head/attitude"] : undefined;
  const dr = fresh("tele/drive") ? d["tele/drive"] : undefined;
  const guard = d["config_auto"]?.guard_en;

  /* Moc jest wspolna dla wszystkich klientow, wiec wysylamy ja przy wejsciu
   * na ekran i po kazdym polaczeniu, zanim ktos ruszy. */
  useFocusEffect(useCallback(() => {
    flora.conn.send("drive_power", power);
    return flora.conn.onConnect(() => flora.conn.send("drive_power", power));
  }, [power]));
  /* Kamery spia na postoju, a bez klatki straznik blokuje przod i pole jazdy
   * nic nie wysyla, wiec sama proba jazdy by ich nie obudzila. */
  useFocusEffect(useCallback(() => {
    if (!online) return;
    const wake = () => flora.conn.send("cams", CAMS_S);
    wake();
    const id = setInterval(wake, CAMS_S * 500);
    return () => clearInterval(id);
  }, [online]));
  useFocusEffect(useCallback(() => () => { if (flora.drive.active) flora.drive.stop(); }, []));
  /* Bryla sprzed "L R" odrzuca luk, a jedzie dalej za ostatnim kierunkiem. */
  useEffect(() => flora.conn.onRaw((rel, text) => {
    if (rel !== "ack/drive") return;
    if (text === "ESP_ERR_INVALID_ARG") { flora.drive.stop(); setOld(true); }
  }), []);
  useEffect(() => { if (!online) setOld(false); }, [online]);

  const hdg = at ? ((at.hdg_deg % 360) + 360) % 360 : null;
  const dist = (mm: number | null | undefined) => (!sf ? "-" : mm == null ? "czysto" : distText(mm));
  const speed = dr ? Math.abs(dr.v_l_mm_s + dr.v_r_mm_s) / 2000 : null;
  const fwdBlocked = !!sf?.en && !sf.fwd;

  let note: [string, string, string] = [mode === "stick" ? "Przesuń gałkę. Puść, żeby stanąć." : "Przytrzymaj strzałkę albo dwie naraz.", c.muted, "transparent"];
  if (!online) note = ["Brak łączności z robotem", c.red, c.redTint];
  else if (dr && dr.stall !== "none") note = ["Utyk koła, skasuj go na ekranie Robot", c.red, c.redTint];
  else if (old) note = ["Zaktualizuj robota: zna tylko 4 kierunki", c.orange, c.orangeTint];
  else if (guard === 0) note = ["Strażnik wyłączony: sam się nie zatrzyma", c.orange, c.orangeTint];
  else if (fwdBlocked && sf.reasons === 1 && sf.front_mm == null) note = ["Czekam na obraz z kamery (ok. 4 s)", c.orange, c.orangeTint];
  else if (fwdBlocked) note = ["Strażnik blokuje jazdę do przodu", c.red, c.redTint];

  return (
    <Screen gap={8}>
      <Title right={<ModeSwitch mode={mode} />}>Jazda</Title>
      <View style={{ height: 180, alignItems: "center" }}>
        <Fan cm={ob?.cm ?? []} valid={ob?.valid ?? false} fov={ob?.fov_deg || 62} />
        <View style={{ position: "absolute", left: 4, top: 0, bottom: 0, justifyContent: "space-between" }}>
          <Value name="Przód" value={dist(sf?.front_mm)} color={fwdBlocked ? c.red : undefined} />
          <Value name="Tył" value={dist(sf?.rear_mm)} />
        </View>
        <View style={{ position: "absolute", right: 4, top: 0, bottom: 0, justifyContent: "space-between" }}>
          <Value right name="Kurs" value={hdg === null ? "-" : hdg.toFixed(0) + "° " + compassPoint(hdg)} />
          <Value right name="Prędkość" value={speed === null ? "-" : speed.toFixed(2) + " m/s"} />
        </View>
      </View>
      <View style={{ minHeight: 36, borderRadius: 18, backgroundColor: note[2], alignItems: "center", justifyContent: "center", paddingHorizontal: 12 }}>
        <Txt size={15} weight="500" color={note[1]}>{note[0]}</Txt>
      </View>
      <View accessibilityLabel="Prędkość" style={{ flexDirection: "row", gap: 4, padding: 4, borderRadius: 18, backgroundColor: c.seg }}>
        {SPEEDS.map(([l, p]) => (
          <Pressable key={p} accessibilityRole="radio" accessibilityLabel={`${l} ${p}%`} accessibilityState={{ selected: power === p }}
                     onPress={() => setPower(p)} style={{ flex: 1, height: 44, borderRadius: 14, alignItems: "center", justifyContent: "center",
                       backgroundColor: power === p ? c.card : "transparent" }}>
            <Txt size={14} weight="600" lines={1}>{l} {p}%</Txt>
          </Pressable>))}
      </View>
      {mode === "stick" ? <Stick sf={sf} off={!online} /> : <Arrows sf={sf} off={!online} />}
    </Screen>
  );
}
