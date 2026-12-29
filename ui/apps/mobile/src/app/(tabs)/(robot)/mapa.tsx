/** Mapa: gdzie jest robot i "jedź tu". Pelne narzedzia (warianty EKF, skan) sa w panelu WWW. */
import {
  GOTO_CODES, PILOT_FAIL_PL, agoText, backdropAlign, distText, fitView, gestureView, gotoProblem, gridStep, label, pilotMoving, toMap, toScreen,
  type Pt, type View as MapView,
} from "@flora/core";
import { router } from "expo-router";
import * as Haptics from "expo-haptics";
import { useMemo, useRef, useState } from "react";
import { ActionSheetIOS, PanResponder, Pressable, View, type GestureResponderEvent } from "react-native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import Svg, { Circle, G, Path, Rect, Text as SvgText } from "react-native-svg";
import { PlaneImage, backdropUri, useBackdrop } from "../../../backdrop";
import { flora, isOnline, useSnapshot } from "../../../flora";
import { Icon, type IconName } from "../../../icons";
import { useTheme } from "../../../theme";
import { Btn, Txt, comma, useBottom, useCommand } from "../../../ui";
import { Credit } from "./tlo";

/** Ruch palca, ponizej ktorego dotkniecie jest wyborem celu, a nie przesuwaniem. */
const TAP_PX = 8;
/** Gestosc sladu do rysowania; w modelu jest co 5 mm. */
const TRAIL_STEP_MM = 30;
const HEADER_H = 60;

/** Slad w ukladzie "ekranowym" w mm (x = -y mapy, y = -x mapy); skale robi <G>. */
function trailPath(tr: Pt[]): string {
  let out = "", last: Pt | null = null;
  tr.forEach((p, i) => {
    if (last && i < tr.length - 1 && Math.hypot(p.x - last.x, p.y - last.y) < TRAIL_STEP_MM) return;
    out += `${last ? "L" : "M"}${-p.y.toFixed(0)} ${-p.x.toFixed(0)}`;
    last = p;
  });
  return out;
}

function Round({ icon, name, on, onPress }: { icon: IconName; name: string; on?: boolean; onPress: () => void }) {
  const c = useTheme();
  return (
    <Pressable accessibilityRole="button" accessibilityLabel={name} accessibilityState={{ selected: !!on }} onPress={onPress}
               style={{ width: 44, height: 44, borderRadius: 22, alignItems: "center", justifyContent: "center",
                        backgroundColor: on ? c.green : c.card }}>
      <Icon name={icon} size={22} color={on ? c.onFill : c.ink} />
    </Pressable>
  );
}

export default function Mapa() {
  const c = useTheme();
  const { top } = useSafeAreaInsets();
  const { content } = useBottom();
  const s = useSnapshot(200);
  const { busy, run } = useCommand();
  const [size, setSize] = useState({ w: 0, h: 0 });
  const [view, setView] = useState<MapView | null>(null);
  const [follow, setFollow] = useState(false);
  const [pick, setPick] = useState<Pt | null>(null);

  const m = flora.map;
  const d = s.data;
  const { w, h } = size;
  const online = isOnline(s);
  const pose = m.pose["tele/pose"];
  const inset = top + HEADER_H;

  /* Dopasowany widok miesci sie pod naglowkiem. */
  const fitted = (): MapView => {
    const f = fitView(m, w, Math.max(80, h - inset));
    return { ...f, cx: f.cx + inset / 2 / f.ppm };
  };
  const known = !!pose || !!m.area || Object.keys(m.tags).length > 0;
  let v = view;
  if (!v && w > 0 && known) { v = fitted(); setView(v); }   /* pierwszy widok, gdy jest co pokazac */
  if (v && follow && pose) v = { ...v, cx: pose.x_mm + inset / 2 / v.ppm, cy: pose.y_mm };

  const { backdrop, hide, remove } = useBackdrop();
  const align = backdrop && !backdrop.hidden ? backdropAlign(backdrop, m.tags) : null;
  const layers = () => {
    if (!backdrop) { router.push("/tlo"); return; }
    ActionSheetIOS.showActionSheetWithOptions({
      title: "Zdjęcie pod mapą", options: [backdrop.hidden ? "Pokaż" : "Ukryj", "Zmień albo popraw", "Usuń", "Anuluj"],
      destructiveButtonIndex: 2, cancelButtonIndex: 3,
    }, (i) => {
      if (i === 0) void hide(!backdrop.hidden);
      else if (i === 1) router.push("/tlo");
      else if (i === 2) void remove();
    });
  };

  /* PanResponder powstaje raz, wiec biezace wartosci bierze z refa. */
  const cur = useRef({ v, w, h });
  cur.current = { v, w, h };
  const pan = useMemo(() => {
    let base: { v: MapView; from: [number, number][] } | null = null;
    let tap = false;
    /* Mapa zaczyna sie w rogu ekranu, wiec pageX/pageY to jej wspolrzedne. */
    const touches = (e: GestureResponderEvent) =>
      e.nativeEvent.touches.slice(0, 2).map((t): [number, number] => [t.pageX, t.pageY]);
    return PanResponder.create({
      onStartShouldSetPanResponder: () => true,
      onMoveShouldSetPanResponder: () => true,
      onPanResponderGrant: () => { base = null; tap = true; },
      onPanResponderMove: (e, g) => {
        const now = cur.current;
        const to = touches(e);
        if (!now.v || !to.length) return;
        if (to.length > 1 || Math.hypot(g.dx, g.dy) > TAP_PX) tap = false;
        if (tap) return;
        /* Doszedl albo odpadl palec = nowy poczatek gestu, bez skoku mapy. */
        if (!base || base.from.length !== to.length) { base = { v: now.v, from: to }; setFollow(false); }
        setView(gestureView(base.v, now.w, now.h, base.from, to));
      },
      onPanResponderRelease: (e) => {
        const now = cur.current;
        if (!tap || !now.v) return;
        const [x, y] = toMap(now.v, now.w, now.h, e.nativeEvent.pageX, e.nativeEvent.pageY);
        setPick({ x: Math.round(x), y: Math.round(y) });
        void Haptics.selectionAsync();
      },
    });
  }, []);

  const tr = m.trail["tele/pose"]!;
  const lastPt = tr[tr.length - 1];
  const trail = useMemo(() => trailPath(tr), [tr, tr.length, lastPt]);

  const pilot = d["tele/pilot"];
  const moving = online && pilotMoving(pilot?.state);
  const goal = moving ? m.target : pick;

  /* ---- panel pod mapa ---- */
  const problem = pick ? gotoProblem(d, pick) : null;
  const guardOff = d["config_auto"]?.guard_en === 0;
  const poseAge = s.lastSeen["tele/pose"] === undefined ? null : (s.now - s.lastSeen["tele/pose"]) / 1000;
  let title = "Dotknij mapy", sub = "Wybierzesz punkt, do którego robot ma pojechać.", value = "", warn = false;
  if (!online) {
    title = pose ? "Ostatnia znana pozycja" : "Brak pozycji robota"; warn = true;
    sub = poseAge === null ? "Robot jest offline." : "Robot jest offline, dane sprzed " + agoText(poseAge) + ".";
  } else if (moving) {
    title = "Jedzie do celu"; value = distText(pilot!.dist_mm);
    sub = pilot!.detour ? "Objeżdża przeszkodę." : "STOP też przerywa jazdę.";
  } else if (pick) {
    title = "Wybrany punkt"; value = pose ? distText(Math.hypot(pick.x - pose.x_mm, pick.y - pose.y_mm)) : "";
    sub = problem ?? (guardOff ? "Strażnik wyłączony: robot nie zatrzyma się przed przeszkodą."
      : m.area ? "W obszarze roboczym." : "Bez obszaru roboczego, sprawdź drogę.");
    warn = !!problem || guardOff;
  } else if (pilot?.state === "failed") {
    title = "Nie dojechał"; sub = "Powód: " + label(PILOT_FAIL_PL, pilot.fail) + ". Dotknij mapy, żeby spróbować znowu."; warn = true;
  } else if (pilot?.state === "done") { title = "Dojechał"; sub = "Dotknij mapy, żeby wybrać następny punkt."; }

  const go = async () => {
    if (!pick) return;
    const p = pick;
    /* Cel do modelu dopiero po ack: spozniony stan "idle" skasowalby go. */
    if ((await run("goto", p.x + " " + p.y, GOTO_CODES)).ok) { flora.map.setTarget(p); setPick(null); }
  };

  return (
    <View style={{ flex: 1, backgroundColor: c.map }}>
      <View style={{ flex: 1, overflow: "hidden" }} accessible accessibilityLabel="Mapa ogrodu" {...pan.panHandlers}
            onLayout={(e) => { const l = e.nativeEvent.layout; setSize({ w: l.width, h: l.height }); }}>
        {v && backdrop && align ? <PlaneImage uri={backdropUri(backdrop)} rect={backdrop.rect} align={align} v={v} w={w} h={h} /> : null}
        {v ? <Drawing photo={!!align} v={v} w={w} h={h} trail={trail} goal={goal} bad={!!problem && !moving} live={online} /> : (
          <View style={{ flex: 1, alignItems: "center", justifyContent: "center" }}><Txt color={c.muted}>Czekam na pozycję robota</Txt></View>)}
        {align && backdrop?.kind === "ortho" ? <View style={{ position: "absolute", right: 12, bottom: 8 }}><Credit /></View> : null}
      </View>

      <View pointerEvents="box-none" style={{ position: "absolute", top: top + 6, left: 16, right: 16, flexDirection: "row", gap: 10, alignItems: "center" }}>
        <Round icon="back" name="Wróć" onPress={() => router.back()} />
        <View style={{ flex: 1 }} pointerEvents="none"><Txt size={22} weight="700">Mapa</Txt></View>
        <Round icon="stake" name="Paliki" onPress={() => router.push("/paliki")} />
        <Round icon="layers" name="Zdjęcie pod mapą" on={!!align} onPress={layers} />
        <Round icon="locate" name="Za robotem" on={follow} onPress={() => { if (follow && v) setView(v); setFollow(!follow); }} />
        <Round icon="fit" name="Pokaż wszystko" onPress={() => { if (w > 0) { setFollow(false); setView(fitted()); } }} />
      </View>

      <View style={{ backgroundColor: c.bg, borderTopLeftRadius: 28, borderTopRightRadius: 28, paddingTop: 18, paddingHorizontal: 16,
                     paddingBottom: content - 6, gap: 12, shadowColor: "#000", shadowOpacity: 0.12, shadowRadius: 20, shadowOffset: { width: 0, height: -6 } }}>
        <View style={{ flexDirection: "row", alignItems: "center", gap: 12, paddingHorizontal: 4, minHeight: 66 }}>
          <View style={{ flex: 1 }}>
            <Txt size={20} weight="700">{title}</Txt>
            <Txt size={15} color={warn ? c.orange : c.muted}>{sub}</Txt>
          </View>
          {value ? <Txt size={26} weight="700">{comma(value)}</Txt> : null}
        </View>
        {moving
          ? <Btn kind="danger" label="Anuluj jazdę" busy={busy} onPress={() => void run("goto", "stop")} />
          : <Btn label="Jedź tu" busy={busy} disabled={!online || !pick || !!problem} onPress={() => void go()} />}
      </View>
    </View>
  );
}

function Drawing({ photo, v, w, h, trail, goal, bad, live }: {
  photo: boolean;  v: MapView; w: number; h: number; trail: string; goal: Pt | null; bad: boolean; live: boolean;
}) {
  const theme = useTheme();
  /* Na zdjeciu napisy i paliki sa ciemne z biala obwodka w obu motywach. */
  const c = photo ? { ...theme, ink: "#14201A", card: "#FFFFFF", blue: "#2F8CFF", orange: "#FF7A1A" } : theme;
  const halo = photo ? "#FFFFFF" : "none";
  const m = flora.map;
  const S = (x: number, y: number) => toScreen(v, w, h, x, y);
  const pose = m.pose["tele/pose"];

  const step = gridStep(v.ppm, 44);
  const [xa, ya] = toMap(v, w, h, 0, h), [xb, yb] = toMap(v, w, h, w, 0);
  let grid = "";
  for (let x = Math.ceil(xa / step) * step; x <= xb; x += step) grid += `M0 ${S(x, 0)[1].toFixed(1)}H${w}`;
  for (let y = Math.ceil(yb / step) * step; y <= ya; y += step) grid += `M${S(0, y)[0].toFixed(1)} 0V${h}`;

  const area = m.area && [...S(m.area[2], m.area[3]), ...S(m.area[0], m.area[1])] as [number, number, number, number];
  const r = pose && S(pose.x_mm, pose.y_mm);
  const g = goal && S(goal.x, goal.y);
  const goalColor = bad ? c.red : c.orange;
  const [ox, oy] = S(0, 0);

  return (
    <Svg width={w} height={h}>
      {photo ? null : <Path d={grid} stroke={c.mapLine} strokeWidth={1} />}
      {area ? <Rect x={area[0]} y={area[1]} width={area[2] - area[0]} height={area[3] - area[1]} rx={4} fill={c.mapArea} fillOpacity={photo ? 0.12 : 0.7}
                    stroke={photo ? "#FFFFFF" : c.green} strokeWidth={2} strokeDasharray="8 6" /> : null}
      {trail ? (
        <G transform={`translate(${ox} ${oy}) scale(${v.ppm})`}>
          <Path d={trail} fill="none" stroke={c.blue} strokeWidth={4 / v.ppm} strokeLinecap="round" strokeLinejoin="round" opacity={photo ? 0.9 : 0.55} />
        </G>) : null}
      {Object.entries(m.tags).map(([id, t]) => {
        const [x, y] = S(t.x, t.y);
        return (
          <G key={id}>
            <Rect x={x - 8} y={y - 8} width={16} height={16} rx={3} fill={c.ink} stroke={halo} strokeWidth={2} />
            {photo ? <SvgText x={x + 14} y={y + 5} fontSize={13} fontWeight="600" fill={halo} stroke={halo} strokeWidth={3}>{"Palik " + id}</SvgText> : null}
            <SvgText x={x + 14} y={y + 5} fontSize={13} fontWeight="600" fill={c.ink}>{"Palik " + id}</SvgText>
          </G>);
      })}
      {r && g ? <Path d={`M${r[0]} ${r[1]}L${g[0]} ${g[1]}`} stroke={goalColor} strokeWidth={3} strokeDasharray="3 8" strokeLinecap="round" /> : null}
      {g ? (
        <G>
          <Circle cx={g[0]} cy={g[1]} r={15} fill="none" stroke={goalColor} strokeWidth={3} />
          <Circle cx={g[0]} cy={g[1]} r={5} fill={goalColor} />
        </G>) : null}
      {r && pose ? (
        <G opacity={live ? 1 : 0.4}>
          {pose.spos_mm ? <Circle cx={r[0]} cy={r[1]} r={pose.spos_mm * v.ppm} fill={c.blue} fillOpacity={0.12} /> : null}
          {/* th rosnie w lewo, obrot w SVG w prawo */}
          <G transform={`translate(${r[0]} ${r[1]}) rotate(${-(pose.th_deg || 0)})`}>
            <Rect x={-15} y={-20} width={30} height={40} rx={6} fill={c.ink} stroke={halo} strokeWidth={2} />
            <Path d="M-7 -8L0 -16L7 -8" fill="none" stroke={c.card} strokeWidth={3} strokeLinecap="round" strokeLinejoin="round" />
          </G>
        </G>) : null}
      {photo ? <Rect x={12} y={h - 30} width={step * v.ppm + 58} height={24} rx={6} fill="#FFFFFF" fillOpacity={0.8} /> : null}
      <Path d={`M20 ${h - 18}h${(step * v.ppm).toFixed(1)}`} stroke={c.ink} strokeWidth={3} />
      <SvgText x={28 + step * v.ppm} y={h - 13} fontSize={13} fill={c.ink}>{comma(String(step / 1000)) + " m"}</SvgText>
    </Svg>
  );
}
