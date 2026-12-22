import {
  compassPoint, distText, isFresh, sectorKind, type DriveDir, type SectorKind, type TeleSafety,
} from "@flora/core";
import { useFocusEffect } from "expo-router";
import * as Haptics from "expo-haptics";
import { useKeepAwake } from "expo-keep-awake";
import { useCallback, useEffect, useState } from "react";
import { Pressable, View } from "react-native";
import Svg, { Circle, Path, Rect } from "react-native-svg";
import { flora, isOnline, useDriveDir, useSnapshot } from "../../flora";
import { Icon, type IconName } from "../../icons";
import { useTheme, type Theme } from "../../theme";
import { Screen, Title, Txt, comma } from "../../ui";

const SPEEDS = [["Wolno", 20], ["Normalnie", 30], ["Szybko", 50]] as const;
const NAMES: Record<DriveDir, [string, IconName]> = {
  fwd: ["Do przodu", "fwd"], back: ["Do tyłu", "rev"], left: ["W lewo", "left"], right: ["W prawo", "turnRight"],
};
const allowed = (sf: TeleSafety | undefined, dir: DriveDir): boolean =>
  !sf?.en || (dir === "fwd" ? sf.fwd : dir === "back" ? sf.rev : sf.turn);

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

/**
 * Przytrzymaj = jedz. Blokada straznika NIE idzie przez `disabled`: wylaczenie
 * przycisku pod palcem polyka onPressOut i kierunek zostalby wlaczony.
 */
function Arrow({ dir, blocked, off }: { dir: DriveDir; blocked: boolean; off: boolean }) {
  const c: Theme = useTheme();
  const active = useDriveDir() === dir;
  const [name, icon] = NAMES[dir];
  const go = () => {
    if (off || blocked) { void Haptics.notificationAsync(Haptics.NotificationFeedbackType.Warning); return; }
    if (flora.drive.dir !== dir) flora.drive.set(dir);
    void Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Light);
  };
  /* Tylko wlasny kierunek: przy dwoch palcach puszczenie pierwszego nie kasuje drugiego. */
  const end = () => { if (flora.drive.dir === dir) flora.drive.stop(); };
  return (
    <Pressable accessibilityRole="button" accessibilityLabel={name + (blocked ? ", zablokowane" : "")}
               accessibilityHint="Przytrzymaj, żeby jechać" accessibilityState={{ disabled: off || blocked, selected: active }}
               onPressIn={go} onPressOut={end}
               style={{ flex: 1, height: 82, borderRadius: 26, alignItems: "center", justifyContent: "center", gap: 2,
                        opacity: off ? 0.45 : 1, borderWidth: 2, borderStyle: blocked ? "dashed" : "solid",
                        borderColor: blocked ? c.red : active ? c.green : c.card,
                        backgroundColor: blocked ? c.redTint : active ? c.green : c.card }}>
      <Icon name={blocked ? "block" : icon} size={blocked ? 28 : 40} width={2.6} color={blocked ? c.red : active ? c.onFill : c.ink} />
      {blocked ? <Txt size={13} weight="600" color={c.red}>blokada</Txt> : null}
    </Pressable>
  );
}

export default function Jazda() {
  useKeepAwake();
  const c = useTheme();
  const s = useSnapshot(200);
  const dir = useDriveDir();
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
  useFocusEffect(useCallback(() => () => { if (flora.drive.dir) flora.drive.stop(); }, []));
  const blockedNow = !!dir && !allowed(sf, dir);
  useEffect(() => { if (blockedNow) flora.drive.stop(); }, [blockedNow]);

  const hdg = at ? ((at.hdg_deg % 360) + 360) % 360 : null;
  const dist = (mm: number | null | undefined) => (!sf ? "-" : mm == null ? "czysto" : distText(mm));
  const speed = dr ? Math.abs(dr.v_l_mm_s + dr.v_r_mm_s) / 2000 : null;
  const arrow = (k: DriveDir) => <Arrow dir={k} blocked={online && !allowed(sf, k)} off={!online} />;
  const fwdBlocked = online && !allowed(sf, "fwd");

  let note: [string, string, string] = ["Przytrzymaj strzałkę. Puść, żeby stanąć.", c.muted, "transparent"];
  if (!online) note = ["Brak łączności z robotem", c.red, c.redTint];
  else if (dr && dr.stall !== "none") note = ["Utyk koła, skasuj go na ekranie Robot", c.red, c.redTint];
  else if (guard === 0) note = ["Strażnik wyłączony: sam się nie zatrzyma", c.orange, c.orangeTint];
  else if (fwdBlocked) note = ["Strażnik blokuje jazdę do przodu", c.red, c.redTint];

  return (
    <Screen gap={8}>
      <Title right={<Txt size={14} weight="500" color={online ? c.green : c.red}>{online ? "na żywo" : "offline"}</Txt>}>Jazda</Title>
      <View style={{ height: 180, alignItems: "center" }}>
        <Fan cm={ob?.cm ?? []} valid={ob?.valid ?? false} fov={ob?.fov_deg || 62} />
        <View style={{ position: "absolute", left: 4, top: 0, bottom: 0, justifyContent: "space-between" }}>
          <Value name="Przód" value={dist(sf?.front_mm)} color={fwdBlocked ? c.red : undefined} />
          <Value name="Tył" value={dist(sf?.rear_mm)} />
        </View>
        <View style={{ position: "absolute", right: 4, top: 0 }}>
          <Value right name="Kurs" value={hdg === null ? "-" : hdg.toFixed(0) + "° " + compassPoint(hdg)} />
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
      <View style={{ gap: 8 }}>
        <View style={{ flexDirection: "row", gap: 8 }}><View style={{ flex: 1 }} />{arrow("fwd")}<View style={{ flex: 1 }} /></View>
        <View style={{ flexDirection: "row", gap: 8 }}>
          {arrow("left")}
          <View accessible style={{ flex: 1, alignItems: "center", justifyContent: "center" }}>
            <Txt size={26} weight="700">{speed === null ? "-" : comma(speed.toFixed(2))}</Txt>
            <Txt size={13} color={c.muted}>m/s</Txt>
          </View>
          {arrow("right")}
        </View>
        <View style={{ flexDirection: "row", gap: 8 }}><View style={{ flex: 1 }} />{arrow("back")}<View style={{ flex: 1 }} /></View>
      </View>
    </Screen>
  );
}
