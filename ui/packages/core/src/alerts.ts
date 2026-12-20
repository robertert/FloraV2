/**
 * Lista uwag: co wymaga reakcji, od najwazniejszego. Pusta lista = wszystko
 * w porzadku (klient sam decyduje, jak to pokazac).
 */
import { isSilent } from "./freshness";
import { MISSION_FAULT_PL, PILOT_FAIL_PL, label } from "./labels";
import type { TopicData } from "./topics";

/** Strumienie, ktorych cisza jest warta uwagi, z nazwa dla czlowieka. */
export const WATCHED_STREAMS: Readonly<Record<string, string>> = {
  "tele/power": "zasilanie",
  "tele/drive": "naped",
  "tele/pose": "pozycja",
  "tele/sonar": "dalmierze",
  "tele/soil": "gleba",
  "head/link": "lacze UART",
  "head/attitude": "orientacja glowicy",
  "head/obstacles": "kamera przeszkod",
};

/** Nazwy strumieni, ktore plynely i ucichly (nigdy nie widziane sie nie licza). */
export function silentStreams(lastSeen: Readonly<Record<string, number>>, now: number): string[] {
  return Object.entries(WATCHED_STREAMS)
    .filter(([topic]) => isSilent(lastSeen, topic, now))
    .map(([, name]) => name);
}

export interface Alert { level: "bad" | "warn"; text: string }

export interface AlertInput {
  data: TopicData;
  connected: boolean;
  status?: string;
  /** Nazwy grup (np. zakladek), w ktorych dane plynely i ucichly. */
  silent?: readonly string[];
}

export function alerts({ data: d, connected, status, silent = [] }: AlertInput): Alert[] {
  const out: Alert[] = [];
  const bad = (text: string) => out.push({ level: "bad", text });
  const warn = (text: string) => out.push({ level: "warn", text });

  if (!connected) bad("brak polaczenia z brokerem");
  else if (status && status !== "online") bad("bryla offline");

  const dr = d["tele/drive"];
  if (dr?.stall && dr.stall !== "none") bad("utyk kola (" + dr.stall + "): kasuj utyk w sterowaniu");
  const w = d["tele/water"];
  if (w?.present === false) bad("zbiornik pusty");
  if (w?.fault && w.fault !== "none") bad("podlewanie: awaria (" + w.fault + ")");
  if (d["head/link"]?.up === false) bad("zerwane lacze UART z glowica");
  const mi = d["tele/mission"];
  if (mi?.state === "fault") bad("awaria misji: " + label(MISSION_FAULT_PL, mi.fault));
  const en = d["tele/energy"];
  if (en?.mode === "survival") bad("bateria: tryb przetrwania");
  else if (en?.mode === "save") warn("bateria: tryb oszczedny");

  if (d["tele/mast"]?.on === false) warn("maszt wylaczony, glowica bez zasilania");
  const sf = d["tele/safety"];
  if (sf?.en && sf.fwd === false) warn("straznik blokuje jazde do przodu");
  const pi = d["tele/pilot"];
  if (pi?.state === "failed") warn("nie dojechal do celu: " + label(PILOT_FAIL_PL, pi.fail));
  const mg = d["head/mag"];
  if (mg?.mag_cal_ok === false) warn("magnetometr bez kalibracji (Szczegolowy > Kalibracje)");
  else if (mg?.mag_disturbed) warn("kompas zaklocony, metal w poblizu?");
  if (silent.length) warn("przestaly plynac dane: " + silent.join(", "));

  return out;
}
