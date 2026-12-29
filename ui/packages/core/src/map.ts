/**
 * Model mapy robota: widok z gory na uklad mapy (tele/pose). Bez rysowania -
 * to robi klient (canvas w panelu, svg w apce). Model jest mutowalny, bo slad
 * ma tysiace punktow i kopiowanie go przy kazdej pozie nie ma sensu;
 * zmiane sygnalizuje licznik version.
 *
 * Uklad ekranu: +x mapy do gory, +y mapy w lewo (jak w hub_nav.c: przod
 * przy zerowaniu do gory, strona znacznika na planszy).
 */
import type { ConfigNav, SeenTag, TelePose } from "./topics";

export interface PoseVariant { topic: string; name: string; color: string; on: boolean }

/** Warianty EKF publikowane przez bryle (tele/pose_<nazwa>). */
export const POSE_VARIANTS: readonly PoseVariant[] = [
  { topic: "tele/pose",           name: "pelny",           color: "#4c9aff", on: true },
  { topic: "tele/pose_odom_tags", name: "odom + znacznik", color: "#3fb950", on: false },
  { topic: "tele/pose_odom",      name: "odometria",       color: "#d29922", on: false },
  { topic: "tele/pose_head",      name: "odom + glowica",  color: "#c678dd", on: false },
  { topic: "tele/pose_gyro_tags", name: "zyro + znacznik", color: "#56b6c2", on: false },
];

export const TRAIL_MAX = 3000;       /* punktow sladu na wariant */
const TRAIL_MIN_STEP_MM = 5;         /* blizsze punkty nie trafiaja do sladu */
export const SEEN_TTL_MS = 3000;     /* jak dlugo rysowac widziane znaczniki */

export interface Pt { x: number; y: number }
export interface CamMount { x: number; y: number; yaw: number; dh: number }

export class MapModel {
  tags: Record<string, Pt> = {};
  area: [number, number, number, number] | null = null;
  cam: CamMount = { x: 295, y: 0, yaw: 0, dh: 0 };
  seen: SeenTag[] | null = null;
  seenAt = 0;
  pose: Record<string, TelePose> = {};
  trail: Record<string, Pt[]> = {};
  target: Pt | null = null;
  version = 0;

  constructor() {
    for (const v of POSE_VARIANTS) this.trail[v.topic] = [];
  }

  /** Zwraca true, gdy wiadomosc dotyczyla mapy. d === null = temat skasowany. */
  ingest(rel: string, d: unknown, now = Date.now()): boolean {
    const o = (d ?? {}) as Record<string, unknown>;
    if (rel.startsWith("config_tags/")) {
      const id = rel.slice(12);
      if (typeof o.x_mm === "number" && typeof o.y_mm === "number") this.tags[id] = { x: o.x_mm, y: o.y_mm };
      else delete this.tags[id];
    } else if (rel === "config_seek") {
      this.area = Array.isArray(o.area) && o.area.length === 4 ? (o.area as [number, number, number, number]) : null;
    } else if (rel === "config_nav") {
      const n = o as ConfigNav;
      if (typeof n.cam_x_mm !== "number") return false;
      this.cam = { x: n.cam_x_mm, y: n.cam_y_mm ?? 0, yaw: n.cam_yaw_deg ?? 0,
                   dh: (n.cam_h_mm ?? 0) - (n.tag_h_mm ?? 0) };
    } else if (rel === "head/tags") {
      this.seen = Array.isArray(o.tags) ? (o.tags as SeenTag[]) : [];
      this.seenAt = now;
    } else if (this.trail[rel] !== undefined && typeof o.x_mm === "number") {
      const p = o as unknown as TelePose;
      this.pose[rel] = p;
      const tr = this.trail[rel]!;
      const last = tr[tr.length - 1];
      if (!last || Math.hypot(last.x - p.x_mm, last.y - p.y_mm) > TRAIL_MIN_STEP_MM) {
        tr.push({ x: p.x_mm, y: p.y_mm });
        if (tr.length > TRAIL_MAX) tr.shift();
      }
    } else if (rel === "tele/pilot") {
      if (o.state === "done" || o.state === "failed" || o.state === "idle") this.target = null;
    } else {
      return false;
    }
    this.version++;
    return true;
  }

  clearTrails(): void {
    for (const k of Object.keys(this.trail)) this.trail[k] = [];
    this.version++;
  }

  /** Inny robot = mapa od zera (cam zostaje domyslna do nastepnego config_nav). */
  reset(): void {
    Object.assign(this, new MapModel(), { version: this.version + 1 });
  }

  setTarget(p: Pt | null): void {
    this.target = p;
    this.version++;
  }

  /**
   * Promienie do widzianych teraz znacznikow: od kamery glownej pozy
   * w kierunku namiaru, na odleglosc pozioma (jak w hub_nav.c).
   */
  seenRays(now = Date.now()): { id: number; from: Pt; to: Pt }[] {
    const p = this.pose["tele/pose"];
    if (!p || !this.seen || now - this.seenAt >= SEEN_TTL_MS) return [];
    const th = (p.th_deg || 0) * Math.PI / 180;
    const c = this.cam;
    const from = {
      x: p.x_mm + c.x * Math.cos(th) - c.y * Math.sin(th),
      y: p.y_mm + c.x * Math.sin(th) + c.y * Math.cos(th),
    };
    return this.seen.map((t) => {
      const a = th - ((t.brg_deg || 0) + (c.yaw || 0)) * Math.PI / 180;   /* brg dodatni w prawo */
      const d = t.mm > Math.abs(c.dh) ? Math.sqrt(t.mm * t.mm - c.dh * c.dh) : t.mm;
      return { id: t.id, from, to: { x: from.x + d * Math.cos(a), y: from.y + d * Math.sin(a) } };
    });
  }
}

/** Widok: srodek w mm mapy i skala w pikselach na mm. */
export interface View { cx: number; cy: number; ppm: number }

/** mapa (x, y) [mm] -> ekran [px] dla plotna w x h. */
export function toScreen(v: View, w: number, h: number, x: number, y: number): [number, number] {
  return [w / 2 - (y - v.cy) * v.ppm, h / 2 - (x - v.cx) * v.ppm];
}

/** ekran [px] -> mapa (x, y) [mm]. */
export function toMap(v: View, w: number, h: number, px: number, py: number): [number, number] {
  return [v.cx - (py - h / 2) / v.ppm, v.cy - (px - w / 2) / v.ppm];
}

export const HOME_SPAN_MM = 10000;
export const PPM_MIN = 0.01;
export const PPM_MAX = 5;

/** Kwadrat HOME_SPAN_MM wokol (0, 0). */
export function homeView(w: number, h: number): View {
  return { cx: 0, cy: 0, ppm: Math.min(w, h) / HOME_SPAN_MM };
}

/** Widok obejmujacy paliki, obszar i robota, z marginesem. */
export function fitView(m: MapModel, w: number, h: number, padMm = 600): View {
  const pts: [number, number][] = Object.values(m.tags).map((t) => [t.x, t.y]);
  if (m.area) pts.push([m.area[0], m.area[1]], [m.area[2], m.area[3]]);
  const p = m.pose["tele/pose"];
  if (p) pts.push([p.x_mm, p.y_mm]);
  if (!pts.length) pts.push([0, 0]);
  const xs = pts.map((q) => q[0]), ys = pts.map((q) => q[1]);
  const x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys);
  return {
    cx: (x0 + x1) / 2, cy: (y0 + y1) / 2,
    ppm: Math.min(w / (y1 - y0 + 2 * padMm), h / (x1 - x0 + 2 * padMm)),
  };
}

/** Zoom kolkiem wokol punktu pod kursorem (ten punkt mapy zostaje w miejscu). */
export function zoomAt(v: View, w: number, h: number, px: number, py: number, factor: number): View {
  const [mx, my] = toMap(v, w, h, px, py);
  const nv = { ...v, ppm: Math.min(PPM_MAX, Math.max(PPM_MIN, v.ppm * factor)) };
  const [nx, ny] = toMap(nv, w, h, px, py);
  return { ...nv, cx: nv.cx + mx - nx, cy: nv.cy + my - ny };
}

/**
 * Dotyk: punkt mapy spod srodka palcow (from) wedruje pod ich nowy srodek (to).
 * Jeden palec przesuwa, dwa takze skaluja. v = widok z poczatku gestu.
 */
export function gestureView(v: View, w: number, h: number, from: [number, number][], to: [number, number][],
                            ppmMin = PPM_MIN): View {
  const mid = (p: [number, number][]): [number, number] =>
    [p.reduce((s, q) => s + q[0], 0) / p.length, p.reduce((s, q) => s + q[1], 0) / p.length];
  const span = (p: [number, number][]) => (p.length < 2 ? 1 : Math.max(1, Math.hypot(p[0]![0] - p[1]![0], p[0]![1] - p[1]![1])));
  const [fx, fy] = mid(from), [tx, ty] = mid(to);
  const [mx, my] = toMap(v, w, h, fx, fy);
  const nv = { ...v, ppm: Math.min(PPM_MAX, Math.max(ppmMin, (v.ppm * span(to)) / span(from))) };
  const [nx, ny] = toMap(nv, w, h, tx, ty);
  return { ...nv, cx: nv.cx + mx - nx, cy: nv.cy + my - ny };
}

/** Krok siatki: 0,5 m, podwajany az linie beda co najmniej minPx od siebie. */
export function gridStep(ppm: number, minPx: number): number {
  let step = 500;
  while (step * ppm < minPx) step *= 2;
  return step;
}
