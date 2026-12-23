import { createStore } from "zustand/vanilla";
import type { LogLine, TopicData } from "./topics";

export type ConnState = "disconnected" | "connecting" | "connected";
export type LogSource = "bryla" | "glowica" | "kamera";

export interface AckInfo { cmd: string; text: string; head: boolean; ok: boolean; t: number }
export interface LogEntry { id: number; t: number; src: LogSource; line: LogLine }

export interface RobotState {
  conn: ConnState;
  /** Ostatni blad brokera (np. odmowa logowania); czyszczony po polaczeniu. */
  connError: string;
  /** Temat "status" bryly (LWT): online / offline. */
  status?: string;
  /** Temat "headstatus" - wlasne polaczenie glowicy z brokerem. */
  headStatus?: string;
  /** Temat "camstatus" - WiFi modulu kamery przeszkod, wlaczane na zadanie. */
  camStatus?: string;
  /** Ostatni payload kazdego tematu JSON. */
  data: TopicData;
  /** Temat -> czas odbioru [ms]. */
  lastSeen: Record<string, number>;
  lastAck?: AckInfo;
  /** Logi robota, najnowsze na poczatku. */
  logs: LogEntry[];
}

export const LOG_MAX = 200;

export const initialState = (): RobotState => ({
  conn: "disconnected", connError: "", data: {}, lastSeen: {}, logs: [],
});

let logId = 0;

/**
 * Wiadomosc -> zmiana stanu. Czysta funkcja: ten sam wynik dla tych samych
 * danych, bez MQTT i bez zegara (now z zewnatrz), wiec da sie ja testowac.
 * Zwraca null, gdy wiadomosc nic nie zmienia (np. uszkodzony JSON).
 */
export function applyMessage(s: RobotState, rel: string, text: string, now: number): Partial<RobotState> | null {
  if (rel === "status") return { status: text };
  if (rel === "headstatus") return { headStatus: text };
  if (rel === "camstatus") return { camStatus: text };

  if (rel === "tele/log" || rel === "head/log" || rel === "head/camlog") {
    let line: LogLine;
    try { line = JSON.parse(text) as LogLine; } catch { return null; }
    const entry: LogEntry = { id: ++logId, t: now, src: rel === "head/log" ? "glowica" : rel === "head/camlog" ? "kamera" : "bryla", line };
    return { logs: [entry, ...s.logs].slice(0, LOG_MAX) };
  }

  if (rel.startsWith("camack/")) {
    return { lastAck: { cmd: "kamera " + rel.slice(7), text, head: true, ok: text === "ok", t: now } };
  }
  if (rel.startsWith("ack/") || rel.startsWith("headack/")) {
    const head = rel.startsWith("headack/");
    return { lastAck: { cmd: rel.slice(head ? 8 : 4), text, head, ok: text === "ok", t: now } };
  }

  /* Pusty payload z retain = temat skasowany (np. usuniety palik). */
  if (text === "") {
    if (!(rel in s.data)) return null;
    const data = { ...s.data };
    delete data[rel];
    return { data };
  }

  let d: unknown;
  try { d = JSON.parse(text); } catch { return null; }
  if (d === null || typeof d !== "object") return null;

  /* tele/water ma dwoch nadawcow (zbiornik i podlewanie) - sklejamy pola,
   * inaczej kazda wiadomosc kasowalaby polowe danych drugiej. */
  const value = rel === "tele/water" ? { ...(s.data["tele/water"] ?? {}), ...d } : d;
  return {
    data: { ...s.data, [rel]: value },
    lastSeen: { ...s.lastSeen, [rel]: now },
  };
}

export type RobotStore = ReturnType<typeof createRobotStore>;

export function createRobotStore() {
  return createStore<RobotState>()(() => initialState());
}

/** Odbior wiadomosci do store; zegar wstrzykiwany dla testow. */
export function ingest(store: RobotStore, rel: string, text: string, now = Date.now()): void {
  const patch = applyMessage(store.getState(), rel, text, now);
  if (patch) store.setState(patch);
}
