/**
 * Jazda do punktu z mapy (cmd/goto "x y" w mm). Powody odmowy sprawdzane
 * z gory, bo robot na wszystko odpowiada tylko dwoma kodami (hub_pilot.c:
 * precheck i area_check). Ostatnie slowo i tak ma robot.
 */
import type { Pt } from "./map";
import type { TopicData } from "./topics";

/** hub_autocfg.h HUB_AREA_MARGIN_MM: srodek robota trzyma sie tyle od granicy. */
export const AREA_MARGIN_MM = 400;

export type Area = [number, number, number, number];

/** Obszar, w ktorym wolno postawic cel; null = za maly na jakikolwiek cel. */
export function innerArea(a: Area, margin = AREA_MARGIN_MM): Area | null {
  const r: Area = [a[0] + margin, a[1] + margin, a[2] - margin, a[3] - margin];
  return r[0] <= r[2] && r[1] <= r[3] ? r : null;
}

export function areaAllows(area: Area | null | undefined, p: Pt): boolean {
  if (!area) return true;   /* bez obszaru robot nie sprawdza celu */
  const r = innerArea(area);
  return !!r && p.x >= r[0] && p.x <= r[2] && p.y >= r[1] && p.y <= r[3];
}

/** Dlaczego robot nie pojedzie do punktu; null = moze jechac. */
export function gotoProblem(d: TopicData, p: Pt): string | null {
  if (!d["tele/pose"]) return "Robot nie podał jeszcze swojej pozycji.";
  if (d["config_auto"]?.pilot_en === 0) return "Włącz \"Jazda do punktu\" w Ustawieniach.";
  const mode = d["config_drive"]?.drive_mode;
  if (mode && mode !== "pid") return "Napęd musi być w trybie PID, zmienisz to w panelu WWW.";
  const stall = d["tele/drive"]?.stall;
  if (stall && stall !== "none") return "Najpierw skasuj utyk koła.";
  if (!areaAllows(d["config_seek"]?.area, p)) return "Za blisko granicy albo poza obszarem roboczym.";
  return null;
}

/** Odmowy cmd/goto, gdy wstepne sprawdzenie nic nie znalazlo. */
export const GOTO_CODES: Record<string, string> = {
  ESP_ERR_NOT_ALLOWED: "cel jest poza obszarem albo jazda do punktu jest wyłączona",
  ESP_ERR_INVALID_STATE: "napęd albo nawigacja nie są gotowe",
};

export const pilotMoving = (state: string | undefined): boolean =>
  state === "turn" || state === "drive" || state === "final";
