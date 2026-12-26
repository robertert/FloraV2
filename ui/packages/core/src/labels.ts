/**
 * Stany z firmware przetlumaczone na zwykly jezyk. Nazwy stanow pochodza
 * z funkcji state_name()/fail_name()/fault_name()/mode_name() w hub/main/.
 * Nieznana nazwa zostaje surowa (label() ja zwraca), zeby nowy stan
 * w firmware nie znikal z ekranu.
 */
export const PILOT_PL: Record<string, string> = {
  idle: "czeka", turn: "obraca się do celu", drive: "jedzie do celu",
  final: "dojeżdża do celu", done: "dojechał", failed: "nie dojechał",
};
export const PILOT_FAIL_PL: Record<string, string> = {
  no_progress: "brak postępu", timeout: "za długo", cancelled: "przerwane", blocked: "przeszkoda", safety: "zabezpieczenie",
};
export const MISSION_PL: Record<string, string> = {
  idle: "czeka", dwell: "stoi na miejscu", seek_move: "szuka miejsca",
  seek_measure: "mierzy światło", water: "podlewa", low_batt: "słaba bateria",
  hold: "wstrzymany", fault: "awaria misji",
};
export const MISSION_FAULT_PL: Record<string, string> = { stall: "utyk koła", blocked: "przeszkoda" };
/** tele/drive.stall */
export const STALL_PL: Record<string, string> = {
  left: "lewe koło stoi mimo napędu", right: "prawe koło stoi mimo napędu", current: "silniki przeciążone",
};
export const WATER_PL: Record<string, string> = {
  ok: "gleba wilgotna", dry: "sucho", dosing: "podlewa", soak: "woda wsiąka",
  no_water: "brak wody", limit: "limit dzienny", no_sensor: "brak czujnika gleby",
  fault: "awaria", off: "wyłączone", no_cal: "gleba bez kalibracji",
};
/** tele/water.fault */
export const WATER_FAULT_PL: Record<string, string> = {
  no_rise: "gleba nie reaguje na wodę", pump: "pompka",
};
export const ENERGY_PL: Record<string, string> = {
  normal: "normalny", save: "oszczędny", survival: "przetrwanie",
};

export const label = (map: Record<string, string>, key: string | undefined | null): string =>
  key == null ? "" : map[key] ?? key;

const COMPASS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"] as const;
export function compassPoint(deg: number): string {
  const h = ((deg % 360) + 360) % 360;
  return COMPASS[Math.round(h / 45) % 8]!;
}

/** Odleglosc czytelnie: ponizej metra w cm, wyzej w m. */
export const distText = (mm: number): string =>
  mm < 1000 ? (mm / 10).toFixed(0) + " cm" : (mm / 1000).toFixed(1) + " m";

/** Status dalmierza (hub_telemetry.c): etykieta i poziom. */
export const SONAR_STATUS: Record<string, [string, "ok" | "warn" | "bad" | ""]> = {
  ok: ["ok", "ok"],
  echo: ["brak echa", "bad"],
  range: ["za blisko / za daleko", "warn"],
  err: ["blad", "bad"],
  busy: ["zajety (poprzedni strzal)", "warn"],
  off: ["nie mierzony", ""],
  nodata: ["brak pola - stary firmware?", "bad"],
};

/** Wynik kalibracji magnetometru (head/mag_cal.cal_status). */
export const MAG_CAL_STATUS: Record<number, string> = {
  0: "ok", 1: "za malo probek", 2: "niepelny obrot", 3: "brak elipsy",
  4: "duzy rozrzut", 5: "elipsa zbyt splaszczona (zelazo przy czujniku)",
};

/** Wynik kalibracji poziomu (head/level_cal.lvl_status). */
export const LEVEL_CAL_STATUS: Record<number, string> = {
  0: "zapisane", 1: "ruch w trakcie", 2: "brak kroku 1", 3: "krok 1 ok - obroc o 180 i krok 2",
};

/** Bramka kompasu slonecznego (tele/nav_sun.gate). */
export const SUN_GATE: Record<number, string> = {
  0: "przyjety", 1: "za ciemno (lampa?)", 2: "noc / brak czasu UTC", 3: "niestabilny",
  4: "niezgodny z magnetometrem",
};

/** Opisy przelacznikow automatyki (config_auto). */
export const SWITCH_PL: Record<string, string> = {
  guard_en: "straznik napedu", pilot_en: "pilot (jazda do punktu)", water_en: "podlewanie",
  mission_en: "misja (szukanie miejsca)", sleep_en: "sen przy slabej baterii",
  mdd_key_en: "klucz 12 V sterownika silnikow (MDD10A)",
};

/** Stany OTA, w ktorych pokazujemy pasek postepu. */
export const OTA_ACTIVE = ["starting", "downloading", "verifying", "rebooting"];
