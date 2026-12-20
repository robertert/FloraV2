/**
 * Jedna instancja rdzenia na cala karte przegladarki i hooki React do niej.
 */
import { createFlora, type RobotState } from "@flora/core";
import { useEffect, useState, useSyncExternalStore } from "react";
import { useStore } from "zustand";

export const flora = createFlora();

/** Wycinek stanu robota; komponent odswieza sie tylko, gdy wycinek sie zmieni. */
export function useRobot<T>(selector: (s: RobotState) => T): T {
  return useStore(flora.store, selector);
}

/** Zegar do wieku danych: odswieza komponent co periodMs. */
export function useNow(periodMs = 250): number {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const id = setInterval(() => setNow(Date.now()), periodMs);
    return () => clearInterval(id);
  }, [periodMs]);
  return now;
}

export function useDriveDir() {
  return useSyncExternalStore(
    (cb) => flora.drive.subscribe(cb),
    () => flora.drive.dir,
  );
}

/* ---- surowe wiadomosci do zakladki Logi: zbierane od startu, nie tylko
 * przy otwartej zakladce (jak w starym panelu) ---- */
export interface RawLine { id: number; t: number; rel: string; text: string }
export const RAW_MAX = 400;
export const rawLog = { lines: [] as RawLine[], paused: false };
let rawId = 0;
flora.conn.onRaw((rel, text) => {
  if (rawLog.paused) return;
  rawLog.lines.push({ id: ++rawId, t: Date.now(), rel, text });
  if (rawLog.lines.length > RAW_MAX) rawLog.lines.shift();
});

/* ---- ustawienia pamietane w przegladarce (te same klucze co stary panel) ---- */
export function load(key: string, def: string): string {
  try { return localStorage.getItem(key) ?? def; } catch { return def; }
}
export function save(key: string, val: string): void {
  try { localStorage.setItem(key, val); } catch { /* tryb prywatny */ }
}
