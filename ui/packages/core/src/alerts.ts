/**
 * Lista uwag: co wymaga reakcji, od najwazniejszego. Pusta lista = wszystko
 * w porzadku (klient sam decyduje, jak to pokazac).
 */
import { isSilent } from "./freshness";
import { MISSION_FAULT_PL, PILOT_FAIL_PL, STALL_PL, WATER_FAULT_PL, label } from "./labels";
import type { TopicData } from "./topics";

/** Strumienie, ktorych cisza jest warta uwagi, z nazwa dla czlowieka. */
export const WATCHED_STREAMS: Readonly<Record<string, string>> = {
  "tele/power": "zasilanie",
  "tele/drive": "napęd",
  "tele/pose": "pozycja",
  "tele/sonar": "dalmierze",
  "tele/soil": "gleba",
  "head/link": "łącze UART",
  "head/attitude": "orientacja głowicy",
  "head/obstacles": "kamera przeszkód",
};

/** Nazwy strumieni, ktore plynely i ucichly (nigdy nie widziane sie nie licza). */
export function silentStreams(lastSeen: Readonly<Record<string, number>>, now: number): string[] {
  return Object.entries(WATCHED_STREAMS)
    .filter(([topic]) => isSilent(lastSeen, topic, now))
    .map(([, name]) => name);
}

/** Akumulatora LiFePO4 nie wolno ladowac ponizej 0 st C; ostrzegamy z zapasem. */
export const BATT_COLD_C = 5;
export const BATT_FREEZE_C = 0;

/** Rodzaj uwagi - klient dobiera po nim akcje (np. "Kasuj utyk"). */
export type AlertId =
  | "broker" | "offline" | "stall" | "tank" | "water" | "uart" | "mission" | "battery" | "cold"
  | "mast" | "guard" | "pilot" | "compass" | "silent";
export interface Alert { id: AlertId; level: "bad" | "warn"; text: string }

export interface AlertInput {
  data: TopicData;
  connected: boolean;
  status?: string;
  /** Nazwy grup (np. zakladek), w ktorych dane plynely i ucichly. */
  silent?: readonly string[];
}

export function alerts({ data: d, connected, status, silent = [] }: AlertInput): Alert[] {
  const out: Alert[] = [];
  const bad = (id: AlertId, text: string) => out.push({ id, level: "bad", text });
  const warn = (id: AlertId, text: string) => out.push({ id, level: "warn", text });

  if (!connected) bad("broker", "brak połączenia z brokerem");
  else if (status && status !== "online") bad("offline", "bryła offline");

  const dr = d["tele/drive"];
  if (dr?.stall && dr.stall !== "none") bad("stall", label(STALL_PL, dr.stall) + ": kasuj utyk w sterowaniu");
  const w = d["tele/water"];
  if (w?.present === false) bad("tank", "zbiornik pusty");
  if (w?.fault && w.fault !== "none") bad("water", "podlewanie: awaria (" + label(WATER_FAULT_PL, w.fault) + ")");
  if (d["head/link"]?.up === false) bad("uart", "zerwane łącze UART z głowicą");
  const mi = d["tele/mission"];
  if (mi?.state === "fault") bad("mission", "awaria misji: " + label(MISSION_FAULT_PL, mi.fault));
  const en = d["tele/energy"];
  if (en?.mode === "survival") bad("battery", "bateria: tryb przetrwania");
  else if (en?.mode === "save") warn("battery", "bateria: tryb oszczędny");

  const temps = (d["tele/temp"]?.c ?? []).filter((t): t is number => typeof t === "number" && Number.isFinite(t));
  if (temps.length) {
    const t = Math.min(...temps);
    const shown = t.toFixed(1).replace(".", ",") + "°C";
    if (t <= BATT_FREEZE_C) bad("cold", "akumulator " + shown + ": nie wolno ładować, przenieś robota do ciepła");
    else if (t < BATT_COLD_C) warn("cold", "akumulator " + shown + ": blisko 0°C, przenieś robota do ciepła");
  }

  if (d["tele/mast"]?.on === false) warn("mast", "maszt wyłączony, głowica bez zasilania");
  const sf = d["tele/safety"];
  if (sf?.en && sf.fwd === false) warn("guard", "strażnik blokuje jazdę do przodu");
  const pi = d["tele/pilot"];
  if (pi?.state === "failed") warn("pilot", "nie dojechał do celu: " + label(PILOT_FAIL_PL, pi.fail));
  const mg = d["head/mag"];
  if (mg?.mag_cal_ok === false) warn("compass", "magnetometr bez kalibracji (panel: Szczegółowy > Kalibracje)");
  else if (mg?.mag_disturbed) warn("compass", "kompas zakłócony, metal w pobliżu?");
  if (silent.length) warn("silent", "przestały płynąć dane: " + silent.join(", "));

  return out;
}
