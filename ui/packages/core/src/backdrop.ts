/**
 * Zdjecie z gory pod mapa robota. Zdjecie ma wlasna plaszczyzne w mm z osiami
 * jak mapa (x w gore, y w lewo), wiec widoki i gesty z map.ts dzialaja na nim
 * bez zmian. Zapisane sa tylko miejsca palikow na zdjeciu; dopasowanie liczy
 * sie z biezacej mapy, wiec przesuniety palik przesuwa tez zdjecie.
 *
 * To jest tylko tlo: robot o nim nie wie.
 */
import type { Pt } from "./map";

export interface GeoAnchor { lat: number; lon: number }
/** Prostokat na plaszczyznie zdjecia [mm]: x0 < x1, y0 < y1. */
export type PlaneRect = [x0: number, y0: number, x1: number, y1: number];

export interface Backdrop {
  kind: "ortho" | "photo";
  file: string;
  rect: PlaneRect;
  /** Id palika -> miejsce na plaszczyznie zdjecia. */
  marks: Record<string, Pt>;
  /** Tylko ortho: srodek plaszczyzny. */
  anchor?: GeoAnchor;
}

/** mapa = [c -s; s c] * p + t; hypot(c, s) = skala. */
export interface Align { c: number; s: number; tx: number; ty: number }

/**
 * Obrot i przesuniecie (z `scale` = null takze skala) najlepiej dopasowane do
 * par punktow. null, gdy sa mniej niz dwie rozne pary.
 */
export function fitAlign(pairs: { p: Pt; m: Pt }[], scale: number | null): Align | null {
  const n = pairs.length;
  if (n < 2) return null;
  const mean = (f: (q: { p: Pt; m: Pt }) => number) => pairs.reduce((s, q) => s + f(q), 0) / n;
  const px = mean((q) => q.p.x), py = mean((q) => q.p.y), mx = mean((q) => q.m.x), my = mean((q) => q.m.y);
  let re = 0, im = 0, pp = 0;
  for (const { p, m } of pairs) {
    const a = p.x - px, b = p.y - py, u = m.x - mx, v = m.y - my;
    re += a * u + b * v; im += a * v - b * u; pp += a * a + b * b;
  }
  const r = Math.hypot(re, im);
  if (pp < 1 || r < 1) return null;
  const k = scale === null ? 1 / pp : scale / r;
  const c = re * k, s = im * k;
  return { c, s, tx: mx - c * px + s * py, ty: my - s * px - c * py };
}

export function applyAlign(a: Align, p: Pt): Pt {
  return { x: a.c * p.x - a.s * p.y + a.tx, y: a.s * p.x + a.c * p.y + a.ty };
}

const pairsOf = (marks: Record<string, Pt>, tags: Record<string, Pt>) =>
  Object.entries(marks).flatMap(([id, p]) => (tags[id] ? [{ p, m: tags[id] }] : []));

/** Zdjecie lotnicze ma znana skale, wlasne nie. */
export function backdropAlign(b: Pick<Backdrop, "kind" | "marks">, tags: Record<string, Pt>): Align | null {
  return fitAlign(pairsOf(b.marks, tags), b.kind === "ortho" ? 1 : null);
}

/** Ile razy odleglosci na mapie robota sa wieksze niz na zdjeciu; 1 = zgodne. */
export function scaleRatio(marks: Record<string, Pt>, tags: Record<string, Pt>): number | null {
  const a = fitAlign(pairsOf(marks, tags), null);
  return a && Math.hypot(a.c, a.s);
}

/** Paliki od najdalszej pary: im dluzsza baza, tym mniejszy blad obrotu. */
export function markOrder(tags: Record<string, Pt>): string[] {
  const ids = Object.keys(tags).sort((a, b) => Number(a) - Number(b));
  let best: [string, string] | null = null, far = -1;
  for (const a of ids) for (const b of ids) {
    if (a >= b) continue;
    const d = Math.hypot(tags[a]!.x - tags[b]!.x, tags[a]!.y - tags[b]!.y);
    if (d > far) { far = d; best = [a, b]; }
  }
  return best ? [...best, ...ids.filter((i) => !best.includes(i))] : ids;
}

/* ---- Geoportal: ortofotomapa Polski (GUGiK), WMS bez klucza ---- */
const WMS = "https://mapy.geoportal.gov.pl/wss/service/PZGIK/ORTO/WMS/StandardResolution";
const R = 6378137;
const rad = (d: number) => (d * Math.PI) / 180;

/** Adres zdjecia dla prostokata wokol kotwicy; dluzszy bok ma `px` pikseli. */
export function orthoUrl(a: GeoAnchor, [x0, y0, x1, y1]: PlaneRect, px: number): string {
  const X = R * rad(a.lon), Y = R * Math.log(Math.tan(Math.PI / 4 + rad(a.lat) / 2));
  const k = 1 / (1000 * Math.cos(rad(a.lat)));   /* mm w terenie -> metry Mercatora */
  /* +y plaszczyzny to zachod, wiec wschodnia krawedz ma y0. */
  const bbox = [X - y1 * k, Y + x0 * k, X - y0 * k, Y + x1 * k].map((v) => v.toFixed(3)).join(",");
  const w = y1 - y0, h = x1 - x0, q = px / Math.max(w, h);
  return `${WMS}?SERVICE=WMS&VERSION=1.3.0&REQUEST=GetMap&LAYERS=Raster&STYLES=&CRS=EPSG:3857` +
    `&BBOX=${bbox}&WIDTH=${Math.round(w * q)}&HEIGHT=${Math.round(h * q)}&FORMAT=image/jpeg`;
}

/** Usluga pokrywa tylko Polske. */
export const inPoland = (a: GeoAnchor) => a.lat > 48.9 && a.lat < 55 && a.lon > 14 && a.lon < 24.8;

/** Kwadrat do zapisania: paliki z otoczeniem, 40-160 m. */
export function orthoRect(marks: Record<string, Pt>): PlaneRect {
  const p = Object.values(marks);
  const xs = p.map((q) => q.x), ys = p.map((q) => q.y);
  const x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys);
  const half = Math.min(80_000, Math.max(20_000, Math.max(x1 - x0, y1 - y0) / 2 + 15_000));
  const cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  return [cx - half, cy - half, cx + half, cy + half];
}
