/** Pasek na kazdym ekranie: co robi robot i STOP. */
import { type AutoSwitch } from "@flora/core";
import * as Haptics from "expo-haptics";
import { useEffect, useRef } from "react";
import { Pressable, View } from "react-native";
import { activity, clearStop, isOnline, pressStop, useDriveText, useSnapshot, useStop } from "./flora";
import { Icon } from "./icons";
import { STOP_RED, useTheme } from "./theme";
import { BAR_H, Btn, Txt, cap, comma, useBottom, useCommand } from "./ui";

const OFF_PL: Partial<Record<AutoSwitch, string>> = { mission_en: "szukanie słońca", water_en: "podlewanie" };
const FAILED_PL: Record<string, string> = { mission: "szukania słońca", "config/water_en": "podlewania", pump: "pompki" };

export function StopBar() {
  const c = useTheme();
  const { bar } = useBottom();
  const s = useSnapshot(500);
  const driving = useDriveText();
  const { busy } = useStop();
  const connected = s.conn === "connected";
  const act = activity(s);
  const auto = s.data["config_auto"];

  /* Dotkniecie zglasza i onTouchStart, i onPressIn. */
  const last = useRef(0);
  const press = () => {
    if (!connected || Date.now() - last.current < 300) return;
    last.current = Date.now();
    void pressStop();
    void Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Heavy);
  };

  let title = cap(act.big);
  let sub = act.sub[0] ?? (auto?.mission_en || auto?.water_en ? "automatyka włączona" : "automatyka wyłączona");
  if (!connected) { title = "STOP nie zadziała"; sub = "użyj wyłącznika na robocie"; }
  else if (!isOnline(s)) { title = "Robot offline"; sub = "STOP może nie dotrzeć"; }
  else if (driving) { title = driving; sub = "puść, żeby stanąć"; }
  else if (s.data["tele/pump"]?.running) { title = "Podlewa"; sub = "pompka pracuje"; }

  return (
    <View style={{ position: "absolute", left: 16, right: 16, bottom: bar, gap: 8 }} pointerEvents="box-none">
      <StopNote />
      <View style={{ height: BAR_H, borderRadius: 30, backgroundColor: c.bar, flexDirection: "row", alignItems: "center",
                     paddingLeft: 22, paddingRight: 6, gap: 12 }}>
        <View style={{ flex: 1 }} accessibilityLiveRegion="polite">
          <Txt weight="600" color={c.barText} lines={1}>{title}</Txt>
          <Txt size={13} color={c.barMuted} lines={1}>{comma(sub)}</Txt>
        </View>
        {/* Od dotkniecia, nie od puszczenia. onTouchStart, bo gdy palec trzyma
            strzalke albo joystick, Pressable nie dostaje drugiego palca. */}
        <View onTouchStart={press}>
        <Pressable accessibilityRole="button" accessibilityLabel="STOP" accessibilityState={{ disabled: !connected }}
                   accessibilityHint="Zatrzymuje napęd, misję i pompkę" disabled={!connected} hitSlop={8}
                   onPressIn={press}
                   onAccessibilityTap={() => void pressStop()}
                   style={({ pressed }) => ({ height: 48, minWidth: 100, borderRadius: 24, alignItems: "center",
                     justifyContent: "center", backgroundColor: connected ? STOP_RED : c.barOff, opacity: pressed ? 0.7 : 1 })}>
          <Txt size={17} weight="700" color={connected ? "#FFFFFF" : c.barMuted} style={{ letterSpacing: 0.5 }}>
            {busy ? "..." : "STOP"}</Txt>
        </Pressable>
        </View>
      </View>
    </View>
  );
}

/** Wynik STOP: co wylaczono i powrot jednym dotknieciem albo glosne "nie dotarlo". */
function StopNote() {
  const c = useTheme();
  const { result } = useStop();
  const { busy, run } = useCommand();
  /* Samo "Zatrzymano." znika: zaslanialoby strzalke do tylu i joystick. */
  const plain = !!result && result.delivered && !result.disabled.length && !result.failed.some((f) => f !== "pump");
  useEffect(() => {
    if (!plain) return;
    const id = setTimeout(clearStop, 2500);
    return () => clearTimeout(id);
  }, [plain, result]);
  if (!result) return null;
  const { delivered, disabled, failed } = result;
  /* Pompka odmawia "off" tylko, gdy nie istnieje - nie ma czego zglaszac. */
  const bad = failed.filter((f) => f !== "pump");
  const ok = delivered && !bad.length;
  const off = disabled.map((k) => OFF_PL[k] ?? k).join(" i ");
  const text = !delivered ? "Robot nie potwierdził STOP. Użyj wyłącznika na robocie."
    : bad.length ? "Napęd stoi, ale nie udało się wyłączyć: " + bad.map((f) => FAILED_PL[f] ?? f).join(", ") + "."
    : off ? "Zatrzymano. Wyłączono " + off + "." : "Zatrzymano.";
  const back = async () => {
    for (const k of disabled) if (!(await run("config/" + k, 1)).ok) return;
    clearStop();
  };
  return (
    <View accessibilityRole="alert" style={{ backgroundColor: ok ? c.card : c.redTint, borderRadius: 22, paddingLeft: 18, paddingVertical: 8,
      paddingRight: 8, flexDirection: "row", alignItems: "center", gap: 8, shadowColor: "#000", shadowOpacity: 0.12, shadowRadius: 14,
      shadowOffset: { width: 0, height: 4 } }}>
      <Txt size={15} weight="500" color={ok ? c.ink : c.red} style={{ flex: 1 }}>{text}</Txt>
      {disabled.length ? <Btn small kind="tint" label="Włącz" busy={busy} onPress={() => void back()} /> : null}
      <Pressable accessibilityRole="button" accessibilityLabel="Zamknij" onPress={clearStop}
                 style={{ width: 44, height: 44, alignItems: "center", justifyContent: "center" }}>
        <Icon name="close" size={20} color={c.muted} />
      </Pressable>
    </View>
  );
}
