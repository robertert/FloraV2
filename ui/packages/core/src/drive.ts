/**
 * Jazda z dead-manem. Klient powtarza cmd/drive co DRIVE_REPEAT_MS, a bryla
 * staje sama po DRIVE_HOLD_MS ciszy (hub/main/hub_remote.c). Zerwane
 * polaczenie albo zamknieta karta = robot staje.
 *
 * Panel uzywa set() (kierunek dziala jak przelacznik), apka move() (kola
 * z osobna, dla joysticka i dwoch strzalek naraz).
 */
import type { TeleSafety } from "./topics";

export type DriveDir = "fwd" | "back" | "left" | "right";
export const DRIVE_REPEAT_MS = 300;
/** Zmiany z move() ida nie czesciej niz co tyle. */
export const DRIVE_MOVE_MS = 100;
/** Tylko informacyjnie - wartosc zyje w firmware. */
export const DRIVE_HOLD_MS = 1500;

/** Lewe i prawe kolo, -100..100 procent ustawionej mocy. */
export type Wheels = readonly [l: number, r: number];
const WORDS: Record<DriveDir, Wheels> = { fwd: [100, 100], back: [-100, -100], left: [-100, 100], right: [100, -100] };
const same = (a: Wheels | null, b: Wheels | null) => a === b || (!!a && !!b && a[0] === b[0] && a[1] === b[1]);

/**
 * Kolo wolniejsze niz ok. 3 mm/s straznik utyku bierze za zablokowane
 * (flora_motors: 5 impulsow na 50 ms), wiec male wartosci sa niedozwolone.
 */
const MIN_WHEEL = 20;
function wheel(x: number): number {
  const p = Math.round(x * 100), a = Math.abs(p);
  return a < MIN_WHEEL / 2 ? 0 : Math.sign(p) * Math.min(100, Math.max(MIN_WHEEL, a));
}

/**
 * v = do przodu, w = w prawo, oba -1..1. Szybsze kolo dostaje dlugosc
 * wektora. Do tylu robot jedzie w te strone, w ktora pokazuje palec (jak
 * samochod na wstecznym), a zadne kolo nie kreci sie wtedy do przodu.
 */
export function mix(v: number, w: number): Wheels {
  let l = v + w, r = v - w;
  if (v < 0) {
    const t = Math.sign(w) * Math.min(Math.abs(w), -v);
    l = v - t; r = v + t;
  }
  const top = Math.max(Math.abs(l), Math.abs(r));
  if (top === 0) return [0, 0];
  const k = Math.min(1, Math.hypot(v, w)) / top;
  return [wheel(l * k), wheel(r * k)];
}

/** Strzalki, takze dwie naraz: skos to luk, przeciwne sie znosza. */
export function arrowWheels(keys: Iterable<DriveDir>): Wheels {
  const k = new Set(keys);
  const v = Number(k.has("fwd")) - Number(k.has("back"));
  const w = Number(k.has("right")) - Number(k.has("left"));
  return mix(v, v ? w * 0.5 : w);
}

const DEAD = 0.18;
const STRAIGHT_DEG = 10, SPIN_DEG = 20, SPIN_KEEP_DEG = 28;
/**
 * Joystick: x w prawo, y do przodu, -1..1. Blisko osi zatrzaskuje jazde prosto
 * i obrot w miejscu; `spinning` (poprzedni wynik) daje histereze, zeby kola
 * nie szarpaly na granicy obrotu i luku.
 */
export function stickWheels(x: number, y: number, spinning: boolean): { wheels: Wheels; spinning: boolean } {
  const d = Math.min(1, Math.hypot(x, y));
  if (d < DEAD) return { wheels: [0, 0], spinning: false };
  const m = (d - DEAD) / (1 - DEAD) * 0.8 + 0.2;
  const off = Math.atan2(Math.abs(x), Math.abs(y)) * 180 / Math.PI;   /* 0 = prosto, 90 = w bok */
  if (90 - off < (spinning ? SPIN_KEEP_DEG : SPIN_DEG)) return { wheels: mix(0, Math.sign(x) * m), spinning: true };
  const a = off < STRAIGHT_DEG ? 0 : off * Math.PI / 180;
  return { wheels: mix(Math.sign(y) * Math.cos(a) * m, Math.sign(x) * Math.sin(a) * m), spinning: false };
}

/** Ta sama regula co flora_guard_permit: luk liczy sie jak jazda, nie obrot. */
export function guardAllows(sf: TeleSafety | undefined, [l, r]: Wheels): boolean {
  if (!sf?.en || (l === 0 && r === 0)) return true;
  const v = (l + r) / 2, w = (r - l) / 2;
  if (Math.abs(v) <= 0.2 * Math.abs(w)) return sf.turn;
  return v > 0 ? sf.fwd : sf.rev;
}

export function driveText(wheels: Wheels | null): string {
  if (!wheels) return "";
  const [l, r] = wheels, v = l + r;
  if (Math.abs(v) <= 0.2 * Math.abs(r - l)) return l > r ? "Obraca się w prawo" : "Obraca się w lewo";
  const side = l === r ? "" : (Math.abs(l) > Math.abs(r)) ? " i w prawo" : " i w lewo";
  return (v > 0 ? "Jedzie do przodu" : "Jedzie do tyłu") + side;
}

type Send = (cmd: string, payload: string) => void;
interface Timers {
  setInterval: (fn: () => void, ms: number) => unknown;
  clearInterval: (id: unknown) => void;
}

export class DriveControl {
  private wheels_: Wheels | null = null;
  private timer: unknown = null;
  private moving = false;   /* timer nalezy do move(), nie do set() */
  private listeners = new Set<(dir: DriveDir | null) => void>();

  constructor(
    private send: Send,
    private timers: Timers = {
      setInterval: (fn, ms) => globalThis.setInterval(fn, ms),
      clearInterval: (id) => globalThis.clearInterval(id as ReturnType<typeof setInterval>),
    },
  ) {}

  get active(): boolean { return this.wheels_ !== null; }
  get wheels(): Wheels | null { return this.wheels_; }
  /** null takze przy luku - wtedy jest tylko wheels. */
  get dir(): DriveDir | null {
    for (const d of Object.keys(WORDS) as DriveDir[]) if (same(WORDS[d], this.wheels_)) return d;
    return null;
  }

  /** Ten sam kierunek drugi raz = stop. */
  set(dir: DriveDir | "stop"): void {
    const next = dir === "stop" || dir === this.dir ? null : WORDS[dir];
    this.clear();
    this.wheels_ = next;
    if (next === null) {
      this.send("drive", "stop");
    } else {
      this.send("drive", dir);
      this.timer = this.timers.setInterval(() => this.send("drive", dir), DRIVE_REPEAT_MS);
    }
    this.notify();
  }

  /** Zadana na kola, wolana dowolnie czesto. Zera zatrzymuja od razu. */
  move(wheels: Wheels): void {
    if (wheels[0] === 0 && wheels[1] === 0) { if (this.active) this.stop(); return; }
    if (same(wheels, this.wheels_)) return;
    this.wheels_ = wheels;
    if (!this.moving) {
      this.clear();
      this.moving = true;
      let sent = wheels, quiet = 0;
      this.send("drive", this.payload());
      this.timer = this.timers.setInterval(() => {
        quiet += DRIVE_MOVE_MS;
        if (same(sent, this.wheels_) && quiet < DRIVE_REPEAT_MS) return;
        sent = this.wheels_!; quiet = 0;
        this.send("drive", this.payload());
      }, DRIVE_MOVE_MS);
    }
    this.notify();
  }

  stop(): void { this.set("stop"); }

  subscribe(cb: (dir: DriveDir | null) => void): () => void {
    this.listeners.add(cb);
    return () => this.listeners.delete(cb);
  }

  /** Cztery kierunki slowem: rozumie je takze starsza bryla. */
  private payload(): string { return this.dir ?? this.wheels_!.join(" "); }

  private notify(): void {
    for (const cb of this.listeners) cb(this.dir);
  }

  private clear(): void {
    if (this.timer !== null) this.timers.clearInterval(this.timer);
    this.timer = null;
    this.moving = false;
  }
}
