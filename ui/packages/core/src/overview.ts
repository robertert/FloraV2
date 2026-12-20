/**
 * Kafelki widoku ogolnego jako czyste funkcje: dane -> co pokazac.
 * Panel i apka rysuja je po swojemu, ale tresc jest jedna.
 */
import {
  ENERGY_PL, MISSION_FAULT_PL, MISSION_PL, PILOT_FAIL_PL, PILOT_PL, WATER_PL,
  compassPoint, distText, label,
} from "./labels";
import { OBSTACLE_CLEAR, OBSTACLE_UNKNOWN, type TopicData } from "./topics";

export type Level = "" | "ok" | "warn" | "bad";

export interface Tile {
  /** Duza wartosc; null = jeszcze brak danych. */
  big: string | null;
  unit?: string;
  /** Linie pod wartoscia, juz bez pustych. */
  sub: string[];
  level: Level;
}

const isNum = (v: unknown): v is number => typeof v === "number" && Number.isFinite(v);
const empty = (): Tile => ({ big: null, sub: [], level: "" });
const nonEmpty = (...s: (string | false | null | undefined)[]): string[] =>
  s.filter((x): x is string => !!x);

/* Progi koloru przeszkody. Wybrane recznie, nie z firmware - straznik
 * napedu (hub_safety.c) ma wlasne. */
export const OBSTACLE_BAD_MM = 300;
export const OBSTACLE_WARN_MM = 700;
const MOVING_MM_S = 5;

/** Co robi robot: pilot > misja > jazda reczna > czeka; utyk i offline wygrywaja. */
export function activityTile(d: TopicData, status?: string): Tile {
  const pi = d["tele/pilot"], mi = d["tele/mission"], dr = d["tele/drive"];
  let big = "czeka";
  let level: Level = "";
  const notes: string[] = [];

  if (pi && (pi.state === "turn" || pi.state === "drive" || pi.state === "final")) {
    big = label(PILOT_PL, pi.state);
    if (isNum(pi.dist_mm)) notes.push("zostalo " + distText(pi.dist_mm));
    if (pi.detour) notes.push("objezdza przeszkode");
  } else if (mi && mi.state && mi.state !== "idle") {
    big = label(MISSION_PL, mi.state);
    level = mi.state === "fault" ? "bad" : mi.state === "low_batt" ? "warn" : "";
    if (mi.fault && mi.fault !== "none") notes.push("powod: " + label(MISSION_FAULT_PL, mi.fault));
  } else if (dr && (Math.abs(dr.v_l_mm_s) > MOVING_MM_S || Math.abs(dr.v_r_mm_s) > MOVING_MM_S)) {
    big = "jedzie recznie";
  }
  if (pi && pi.state === "failed") notes.push("ostatni cel: " + label(PILOT_FAIL_PL, pi.fail));
  if (dr && dr.stall && dr.stall !== "none") { big = "utyk kola"; level = "bad"; }
  if (status && status !== "online") { big = "offline"; level = "bad"; }
  if (dr && isNum(dr.v_l_mm_s) && isNum(dr.v_r_mm_s)) {
    notes.push((Math.abs(dr.v_l_mm_s + dr.v_r_mm_s) / 2000).toFixed(2) + " m/s");
  }
  return { big, sub: notes, level };
}

export function batteryTile(d: TopicData): Tile {
  const pw = d["tele/power"], en = d["tele/energy"];
  if (!pw || !isNum(pw.v)) return empty();
  return {
    big: pw.v.toFixed(1), unit: "V",
    sub: nonEmpty(
      isNum(pw.a) && pw.a.toFixed(2) + " A" + (isNum(pw.w) ? ", " + pw.w.toFixed(0) + " W" : ""),
      en?.mode && "tryb " + label(ENERGY_PL, en.mode),
    ),
    level: en?.mode === "survival" ? "bad" : en?.mode === "save" ? "warn" : "",
  };
}

export interface SoilTile extends Tile { pct: number | null }
export function soilTile(d: TopicData): SoilTile {
  const so = d["tele/soil"];
  if (!so) return { ...empty(), pct: null };
  if (!isNum(so.pct)) {
    return { big: "-", sub: ["brak kalibracji (" + so.mv + " mV)"], level: "", pct: null };
  }
  return { big: so.pct.toFixed(0), unit: "%", sub: [], level: "", pct: Math.max(0, Math.min(100, so.pct)) };
}

export function waterTile(d: TopicData): Tile {
  const w = d["tele/water"];
  if (!w) return empty();
  const t = empty();
  if (w.present === true) { t.big = "jest"; t.level = "ok"; }
  else if (w.present === false) { t.big = "zbiornik pusty"; t.level = "bad"; }
  t.sub = nonEmpty(
    w.state && "podlewanie: " + label(WATER_PL, w.state),
    isNum(w.day_ml) && w.day_ml > 0 && "dzis " + w.day_ml.toFixed(0) + " ml",
  );
  return t;
}

export function weatherTile(d: TopicData): Tile {
  const wx = d["head/weather"];
  if (!wx || !isNum(wx.t_c)) return empty();
  return {
    big: wx.t_c.toFixed(1), unit: "°C",
    sub: nonEmpty(
      isNum(wx.rh_pct) && "wilgotnosc " + wx.rh_pct.toFixed(0) + "%",
      isNum(wx.p_hpa) && wx.p_hpa.toFixed(0) + " hPa",
    ),
    level: "",
  };
}

export interface HeadingTile extends Tile { deg: number | null }
export function headingTile(d: TopicData): HeadingTile {
  const at = d["head/attitude"], mg = d["head/mag"];
  if (!at || !isNum(at.hdg_deg)) return { ...empty(), deg: null };
  const h = ((at.hdg_deg % 360) + 360) % 360;
  const magNote = mg?.mag_cal_ok === false ? "kurs wzgledny (kompas bez kalibracji)"
    : mg?.mag_disturbed ? "kompas zaklocony" : "";
  return {
    big: h.toFixed(0) + "°", unit: compassPoint(h), deg: h,
    sub: nonEmpty(
      isNum(at.pitch_deg) && isNum(at.roll_deg) &&
        "pochylenie " + at.pitch_deg.toFixed(0) + "°, przechyl " + at.roll_deg.toFixed(0) + "°",
      magNote,
    ),
    level: magNote ? "warn" : "",
  };
}

/** Kolor sektora kamery: unknown / clear / near / mid / far. */
export type SectorKind = "unknown" | "clear" | "near" | "mid" | "far";
export function sectorKind(cm: number, valid: boolean): SectorKind {
  if (!valid || cm === OBSTACLE_UNKNOWN || cm > OBSTACLE_CLEAR) return "unknown";
  if (cm === OBSTACLE_CLEAR) return "clear";
  return cm < 50 ? "near" : cm < 150 ? "mid" : "far";
}

export interface ObstacleTile extends Tile { sectors: SectorKind[] }
export function obstacleTile(d: TopicData): ObstacleTile {
  const sn = d["tele/sonar"], ob = d["head/obstacles"], sf = d["tele/safety"];
  let near: number | null = null;
  let src = "";
  if (sn) {
    for (const k of ["a", "b", "c"] as const) {
      const nv = sn[`near_${k}`], mv = sn[`mm_${k}`];
      const v = isNum(nv) ? nv : mv;
      if (isNum(v) && (near === null || v < near)) { near = v; src = "dalmierz " + k.toUpperCase(); }
    }
  }
  const sectors: SectorKind[] = [];
  if (ob && Array.isArray(ob.cm)) {
    for (const cm of ob.cm) {
      sectors.push(sectorKind(cm, ob.valid));
      if (ob.valid && cm > OBSTACLE_UNKNOWN && cm < OBSTACLE_CLEAR && (near === null || cm * 10 < near)) {
        near = cm * 10; src = "kamera";
      }
    }
  }
  const blocked = sf?.en && sf.fwd === false ? "jazda do przodu zablokowana" : "";
  if (near !== null) {
    return {
      big: distText(near), sectors,
      sub: nonEmpty("najblizej: " + src, blocked),
      level: near < OBSTACLE_BAD_MM ? "bad" : near < OBSTACLE_WARN_MM ? "warn" : "",
    };
  }
  if (sn || ob) return { big: "czysto", sectors, sub: nonEmpty(blocked), level: "ok" };
  return { ...empty(), sectors };
}
