import { PUMP_CODES, WATER_PL, label } from "@flora/core";
import { router } from "expo-router";
import { useEffect, useRef, useState } from "react";
import { Pressable, View } from "react-native";
import { isOnline, useSnapshot } from "../../../flora";
import { Icon } from "../../../icons";
import { useTheme } from "../../../theme";
import { Btn, Card, Screen, Toggle, Txt, comma, useCommand } from "../../../ui";

/** hub_telemetry.h HUB_PUMP_MAX_RUN_MS i flora_pump.h min_interval_ms */
const MAX_RUN_S = 10, REST_S = 60;

/** Porcje do wyboru. Bez kalibracji pompki robot zna tylko czas. */
export function doses(mlS: number | undefined): { label: string; payload: string }[] {
  if (!mlS || mlS <= 0) return [3, 6, 10].map((s) => ({ label: s + " s", payload: String(s * 1000) }));
  const max = mlS * MAX_RUN_S;
  const step = max >= 40 ? 5 : 1;
  const ml = [0.25, 0.5, 1].map((k) => Math.max(1, Math.floor((max * k) / step) * step));
  return [...new Set(ml)].map((v) => ({ label: v + " ml", payload: "ml " + v }));
}

export default function Podlewanie() {
  const c = useTheme();
  const s = useSnapshot();
  const { busy, run } = useCommand();
  const [pick, setPick] = useState(0);
  const [ended, setEnded] = useState(0);
  const d = s.data;
  const online = isOnline(s);
  const soil = d["tele/soil"], w = d["tele/water"], cfg = d["config_water"], auto = d["config_auto"];
  const running = d["tele/pump"]?.running ?? false;
  const was = useRef(running);
  useEffect(() => {
    if (was.current && !running) setEnded(Date.now());
    was.current = running;
  }, [running]);
  const rest = Math.max(0, Math.ceil(REST_S - (s.now - ended) / 1000));

  const list = doses(d["config_cal"]?.pump_ml_s);
  const dose = list[Math.min(pick, list.length - 1)]!;
  const dry = cfg?.w_dry, wet = cfg?.w_wet;
  const pct = soil?.pct;
  const day = w?.day_ml !== undefined ? `dziś ${w.day_ml.toFixed(0)}${cfg?.w_day_ml ? " z " + cfg.w_day_ml : ""} ml` : "";
  const mark = (v: number | undefined) => v === undefined ? null
    : <View style={{ position: "absolute", left: `${v}%`, top: -5, width: 3, height: 22, backgroundColor: c.ink }} />;

  return (
    <Screen>
      <View style={{ flexDirection: "row", alignItems: "center", gap: 10, minHeight: 44 }}>
        <Pressable accessibilityRole="button" accessibilityLabel="Wróć" onPress={() => router.back()}
                   style={{ width: 44, height: 44, borderRadius: 22, backgroundColor: c.card, alignItems: "center", justifyContent: "center" }}>
          <Icon name="back" color={c.ink} />
        </Pressable>
        <Txt size={22} weight="700">Podlewanie</Txt>
      </View>

      <View style={{ paddingHorizontal: 4, paddingVertical: 6 }}>
        <Txt size={15} color={c.muted}>Wilgotność gleby</Txt>
        {pct == null ? <Txt size={26} weight="700">{soil ? "Bez kalibracji" : "Brak danych"}</Txt> : (
          <>
            <Txt size={64} weight="700" style={{ letterSpacing: -2 }}>{pct.toFixed(0)}<Txt size={30} weight="700"> %</Txt></Txt>
            <View style={{ height: 12, borderRadius: 6, backgroundColor: c.line, marginVertical: 8 }}>
              <View style={{ width: `${Math.max(0, Math.min(100, pct))}%`, height: 12, borderRadius: 6, backgroundColor: c.blue }} />
              {mark(dry)}{mark(wet)}
            </View>
          </>)}
        {dry !== undefined && wet !== undefined ? <Txt size={14} color={c.muted}>Kreski: sucho {dry}%, dość {wet}%</Txt> : null}
      </View>

      <Card style={{ flexDirection: "row", alignItems: "center", gap: 12, paddingVertical: 12 }}>
        <View style={{ flex: 1 }}>
          <Txt weight="600">Podlewaj automatycznie</Txt>
          <Txt size={14} color={c.muted}>
            {auto?.water_en && w?.state ? "Teraz: " + label(WATER_PL, w.state) : dry !== undefined ? `Gdy gleba spadnie poniżej ${dry}%` : ""}</Txt>
        </View>
        <Toggle label="Podlewaj automatycznie" value={auto ? !!auto.water_en : undefined} disabled={!online}
                onChange={(on) => run("config/water_en", on ? 1 : 0)} />
      </Card>

      <Card style={{ gap: 12 }}>
        <View style={{ flexDirection: "row", justifyContent: "space-between", alignItems: "baseline" }}>
          <Txt size={17} weight="600">Podlej teraz</Txt>
          <Txt size={14} color={c.muted}>{day}</Txt>
        </View>
        <View style={{ flexDirection: "row", gap: 8 }}>
          {list.map((x, i) => {
            const on = x === dose;
            return (
              <Pressable key={x.label} accessibilityRole="radio" accessibilityLabel={x.label} accessibilityState={{ selected: on }}
                         onPress={() => setPick(i)} style={{ flex: 1, height: 60, borderRadius: 16, borderWidth: 2, alignItems: "center",
                           justifyContent: "center", borderColor: on ? c.blue : c.line, backgroundColor: on ? c.blueTint : c.card }}>
                <Txt size={20} weight="700">{comma(x.label)}</Txt>
              </Pressable>);
          })}
        </View>
        {running
          ? <Btn kind="dangerFill" label="Zatrzymaj pompkę" busy={busy} onPress={() => void run("pump", "off")} />
          : <Btn kind="blue" label={rest ? `Następna porcja za ${rest} s` : "Podlej " + dose.label} busy={busy}
                 disabled={!online || rest > 0 || w?.present === false}
                 onPress={() => void run("pump", dose.payload, PUMP_CODES)} />}
        <Txt size={13} color={c.muted}>
          {w?.present === false ? "Zbiornik jest pusty, dolej wody."
            : `Jedna porcja to najwyżej ${MAX_RUN_S} s pracy pompki, następna po minucie.`}</Txt>
      </Card>
    </Screen>
  );
}
