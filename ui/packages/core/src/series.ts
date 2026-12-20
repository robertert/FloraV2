/**
 * Krotka historia pol liczbowych do wykresow ("temat:pole" -> ostatnie N
 * wartosci z czasem). Mutowalna jak MapModel - kopiowanie buforow przy kazdej
 * wiadomosci nie ma sensu; zmiane sygnalizuje version.
 */
export const SERIES_LEN = 150;

export interface Series { t: number[]; v: number[] }

export class SeriesStore {
  private data = new Map<string, Series>();
  version = 0;

  /** Dopisuje kazde pole liczbowe obiektu jako "rel:pole". */
  ingest(rel: string, d: unknown, now = Date.now()): void {
    if (d === null || typeof d !== "object" || Array.isArray(d)) return;
    let any = false;
    for (const [k, v] of Object.entries(d)) {
      if (typeof v !== "number" || !Number.isFinite(v)) continue;
      const key = rel + ":" + k;
      let s = this.data.get(key);
      if (!s) { s = { t: [], v: [] }; this.data.set(key, s); }
      s.t.push(now); s.v.push(v);
      if (s.v.length > SERIES_LEN) { s.t.shift(); s.v.shift(); }
      any = true;
    }
    if (any) this.version++;
  }

  get(key: string): Series | undefined { return this.data.get(key); }

  /** Czysci serie tematu (np. nowy test dalmierzy). */
  clear(rel: string): void {
    for (const k of [...this.data.keys()]) if (k.startsWith(rel + ":")) this.data.delete(k);
    this.version++;
  }
}
