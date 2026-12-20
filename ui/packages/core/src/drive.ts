/**
 * Jazda z dead-manem. Kierunek dziala jak przelacznik: klient powtarza
 * cmd/drive co DRIVE_REPEAT_MS, a bryla staje sama po DRIVE_HOLD_MS ciszy
 * (hub/main/hub_remote.c). Zerwane polaczenie albo zamknieta karta = robot staje.
 */
export type DriveDir = "fwd" | "back" | "left" | "right";
export const DRIVE_REPEAT_MS = 300;
/** Tylko informacyjnie - wartosc zyje w firmware. */
export const DRIVE_HOLD_MS = 1500;

type Send = (cmd: string, payload: string) => void;
interface Timers {
  setInterval: (fn: () => void, ms: number) => unknown;
  clearInterval: (id: unknown) => void;
}

export class DriveControl {
  private dir_: DriveDir | null = null;
  private timer: unknown = null;
  private listeners = new Set<(dir: DriveDir | null) => void>();

  constructor(
    private send: Send,
    private timers: Timers = {
      setInterval: (fn, ms) => globalThis.setInterval(fn, ms),
      clearInterval: (id) => globalThis.clearInterval(id as ReturnType<typeof setInterval>),
    },
  ) {}

  get dir(): DriveDir | null { return this.dir_; }

  /** Ten sam kierunek drugi raz = stop. */
  set(dir: DriveDir | "stop"): void {
    this.clear();
    this.dir_ = dir === "stop" || dir === this.dir_ ? null : dir;
    if (this.dir_ === null) {
      this.send("drive", "stop");
    } else {
      const d = this.dir_;
      this.send("drive", d);
      this.timer = this.timers.setInterval(() => this.send("drive", d), DRIVE_REPEAT_MS);
    }
    for (const cb of this.listeners) cb(this.dir_);
  }

  stop(): void { this.set("stop"); }

  subscribe(cb: (dir: DriveDir | null) => void): () => void {
    this.listeners.add(cb);
    return () => this.listeners.delete(cb);
  }

  private clear(): void {
    if (this.timer !== null) this.timers.clearInterval(this.timer);
    this.timer = null;
  }
}
