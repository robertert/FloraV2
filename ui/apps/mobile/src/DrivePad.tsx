/**
 * Pole jazdy: strzalki (takze dwie naraz) albo joystick. Jedno pole zbiera
 * wszystkie palce samo, bo osobne przyciski React Native widza tylko pierwszy.
 */
import { arrowWheels, guardAllows, stickWheels, type DriveDir, type TeleSafety, type Wheels } from "@flora/core";
import * as Haptics from "expo-haptics";
import { useEffect, useRef, useState } from "react";
import { View, type GestureResponderEvent } from "react-native";
import { flora, useDriveText } from "./flora";
import { Icon, type IconName } from "./icons";
import { useTheme } from "./theme";
import { Txt } from "./ui";

export const PAD_H = 262;
const GAP = 8, KEY_H = (PAD_H - 2 * GAP) / 3;
const RING = 236, KNOB = 88, REACH = (RING - KNOB) / 2;
/** O tyle palec moze zjechac ze strzalki, zanim ja pusci. */
const SLOP = 24;

interface Touch { x0: number; y0: number; x: number; y: number }
interface PadProps { sf: TeleSafety | undefined; off: boolean }

/**
 * `aim` zamienia palce na kola. Po zatrzymaniu z zewnatrz (STOP, zerwanie,
 * wyjscie z apki) pole milczy, az wszystkie palce sie podniosa. Tak samo po
 * blokadzie straznika przy `latch`.
 */
function usePad({ sf, off }: PadProps, latch: boolean, aim: (t: Touch[]) => Wheels) {
  const p = useRef({ touches: new Map<string, Touch>(), locked: false, own: false, warned: false }).current;

  const halt = () => {
    if (!flora.drive.active) return;
    p.own = true;
    flora.drive.stop();
    p.own = false;
  };
  const refuse = () => {
    halt();
    if (latch) p.locked = true;
    if (!p.warned) void Haptics.notificationAsync(Haptics.NotificationFeedbackType.Warning);
    p.warned = true;
  };
  const apply = () => {
    const wheels = aim([...p.touches.values()]);
    if (!p.touches.size) { p.locked = false; p.warned = false; halt(); return; }
    if (p.locked) return;
    if (wheels[0] === 0 && wheels[1] === 0) { halt(); return; }
    if (off || !guardAllows(sf, wheels)) { refuse(); return; }
    p.warned = false;
    flora.drive.move(wheels);
  };

  useEffect(() => flora.drive.subscribe(() => {
    if (!flora.drive.active && !p.own && p.touches.size) p.locked = true;
  }), [p]);
  /* Przeszkoda pojawila sie w trakcie jazdy. */
  const now = flora.drive.wheels;
  const blocked = p.touches.size > 0 && !!now && !guardAllows(sf, now);
  useEffect(() => { if (blocked) refuse(); }, [blocked]);
  /* Zmiana trybu pod palcem albo wyjscie z ekranu. */
  useEffect(() => () => { p.touches.clear(); halt(); }, []);

  const on = (e: GestureResponderEvent, start: boolean) => {
    const { changedTouches, touches } = e.nativeEvent;
    for (const t of changedTouches) {
      const id = String(t.identifier), old = p.touches.get(id);
      if (old) { old.x = t.locationX; old.y = t.locationY; }
      else if (start) p.touches.set(id, { x0: t.locationX, y0: t.locationY, x: t.locationX, y: t.locationY });
    }
    /* Zgubione puszczenie nie moze zostawic jadacego robota. */
    const live = new Set(touches.map((t) => String(t.identifier)));
    for (const id of p.touches.keys()) if (!live.has(id)) p.touches.delete(id);
    apply();
  };
  const end = (e: GestureResponderEvent) => {
    for (const t of e.nativeEvent.changedTouches) p.touches.delete(String(t.identifier));
    on(e, false);
  };
  return {
    pointerEvents: "box-only" as const,   /* locationX zawsze wzgledem pola */
    onStartShouldSetResponder: () => true,   /* ekran nie przewija sie pod palcem */
    onResponderTerminationRequest: () => false,
    onTouchStart: (e: GestureResponderEvent) => on(e, true),
    onTouchMove: (e: GestureResponderEvent) => on(e, false),
    onTouchEnd: end,
    onTouchCancel: () => { p.touches.clear(); apply(); },
  };
}

const KEYS: { dir: DriveDir; col: number; row: number; name: string; icon: IconName }[] = [
  { dir: "fwd", col: 1, row: 0, name: "Do przodu", icon: "fwd" },
  { dir: "left", col: 0, row: 1, name: "W lewo", icon: "left" },
  { dir: "right", col: 2, row: 1, name: "W prawo", icon: "turnRight" },
  { dir: "back", col: 1, row: 2, name: "Do tyłu", icon: "rev" },
];

export function Arrows(props: PadProps) {
  const c = useTheme();
  const [w, setW] = useState(0);
  const [held, setHeld] = useState("");
  const keyW = (w - 2 * GAP) / 3;
  const inside = (k: (typeof KEYS)[number], x: number, y: number, slop: number) => {
    const x0 = k.col * (keyW + GAP), y0 = k.row * (KEY_H + GAP);
    return x >= x0 - slop && x <= x0 + keyW + slop && y >= y0 - slop && y <= y0 + KEY_H + slop;
  };
  const pad = usePad(props, true, (touches) => {
    const dirs = touches.flatMap((t) => {
      const k = KEYS.find((q) => inside(q, t.x0, t.y0, 0));
      return k && inside(k, t.x, t.y, SLOP) ? [k.dir] : [];
    });
    const id = dirs.join();
    if (id !== held) {
      setHeld(id);
      if (dirs.length) void Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Light);
    }
    return arrowWheels(dirs);
  });
  /* Podswietlenie znaczy "jedzie", nie "palec lezy": po STOP gasnie pod palcem. */
  const driving = useDriveText() !== "";
  const down = held.split(",");
  return (
    <View {...pad} onLayout={(e) => setW(e.nativeEvent.layout.width)} style={{ height: PAD_H }}>
      {w > 0 && KEYS.map((k) => {
        const blocked = !props.off && !guardAllows(props.sf, arrowWheels([k.dir]));
        const on = driving && down.includes(k.dir);
        return (
          <View key={k.dir} accessible accessibilityRole="button" accessibilityLabel={k.name + (blocked ? ", zablokowane" : "")}
                accessibilityHint="Przytrzymaj, żeby jechać" accessibilityState={{ disabled: props.off || blocked, selected: on }}
                style={{ position: "absolute", left: k.col * (keyW + GAP), top: k.row * (KEY_H + GAP), width: keyW, height: KEY_H,
                         borderRadius: 26, alignItems: "center", justifyContent: "center", gap: 2, opacity: props.off ? 0.45 : 1,
                         borderWidth: 2, borderStyle: blocked ? "dashed" : "solid",
                         borderColor: blocked ? c.red : on ? c.green : c.card, backgroundColor: blocked ? c.redTint : on ? c.green : c.card }}>
            <Icon name={blocked ? "block" : k.icon} size={blocked ? 28 : 40} width={2.6} color={blocked ? c.red : on ? c.onFill : c.ink} />
            {blocked ? <Txt size={13} weight="600" color={c.red}>blokada</Txt> : null}
          </View>);
      })}
    </View>
  );
}

export function Stick(props: PadProps) {
  const c = useTheme();
  const [w, setW] = useState(0);
  const [knob, setKnob] = useState<[number, number] | null>(null);
  const spinning = useRef(false);
  const driving = useDriveText() !== "";
  const cx = w / 2, cy = PAD_H / 2;
  const pad = usePad(props, false, ([t]) => {
    /* Galka idzie za ruchem od miejsca dotkniecia: samo polozenie palca nie rusza robota. */
    if (!t || Math.hypot(t.x0 - cx, t.y0 - cy) > RING / 2) { spinning.current = false; setKnob(null); return [0, 0]; }
    const dx = t.x - t.x0, dy = t.y - t.y0;
    const k = Math.min(1, REACH / Math.max(1, Math.hypot(dx, dy)));
    setKnob([dx * k, dy * k]);
    const s = stickWheels(dx * k / REACH, -dy * k / REACH, spinning.current);
    spinning.current = s.spinning;
    return s.wheels;
  });
  const blocked = (dir: DriveDir) => !props.off && !guardAllows(props.sf, arrowWheels([dir]));
  const mark = (dir: DriveDir, icon: IconName, at: object) => (
    <View style={{ position: "absolute", ...at }}>
      <Icon name={blocked(dir) ? "block" : icon} size={26} width={2.4} color={blocked(dir) ? c.red : c.muted} />
    </View>);
  const mid = (RING - 26) / 2 - 2;
  return (
    <View {...pad} onLayout={(e) => setW(e.nativeEvent.layout.width)}
          accessible accessibilityLabel="Joystick" accessibilityHint="Przytrzymaj i przesuń w stronę jazdy" accessibilityState={{ disabled: props.off }}
          style={{ height: PAD_H, alignItems: "center", justifyContent: "center", opacity: props.off ? 0.45 : 1 }}>
      <View style={{ width: RING, height: RING, borderRadius: RING / 2, backgroundColor: c.card, borderWidth: 2, borderColor: c.line,
                     alignItems: "center", justifyContent: "center" }}>
        {mark("fwd", "fwd", { top: 8, left: mid })}
        {mark("back", "rev", { bottom: 8, left: mid })}
        {mark("left", "left", { left: 8, top: mid })}
        {mark("right", "turnRight", { right: 8, top: mid })}
        <View style={{ width: KNOB, height: KNOB, borderRadius: KNOB / 2, backgroundColor: knob && driving ? c.green : c.ink,
                       transform: [{ translateX: knob?.[0] ?? 0 }, { translateY: knob?.[1] ?? 0 }] }} />
      </View>
    </View>
  );
}
