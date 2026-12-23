/**
 * Komenda z potwierdzeniem. Bryla odpowiada na ack/<komenda>: "ok" albo
 * nazwa bledu ESP (hub_remote.c). Ack nie ma numeru, wiec dwie rowne komendy
 * naraz sa nie do odroznienia - klient blokuje przycisk na czas czekania.
 */
import type { FloraConnection } from "./connection";

export const ACK_TIMEOUT_MS = 3000;

export type CommandResult =
  | { ok: true }
  /** refused = robot odmowil (code), timeout = brak odpowiedzi, offline = nie wyslano. */
  | { ok: false; why: "refused"; code: string }
  | { ok: false; why: "timeout" }
  | { ok: false; why: "offline" };

type Conn = Pick<FloraConnection, "connected" | "send" | "onRaw"> & Partial<Pick<FloraConnection, "sendHead">>;

export function command(
  conn: Conn, cmd: string, payload: string | number = "", timeoutMs = ACK_TIMEOUT_MS,
  /** Komenda do glowicy: headcmd/<cmd>, odpowiedz na headack/<cmd>. */
  head = false,
): Promise<CommandResult> {
  if (!conn.connected) return Promise.resolve({ ok: false, why: "offline" });
  return new Promise((resolve) => {
    const done = (r: CommandResult) => { clearTimeout(timer); off(); resolve(r); };
    const timer = setTimeout(() => done({ ok: false, why: "timeout" }), timeoutMs);
    const off = conn.onRaw((rel, text) => {
      if (rel === (head ? "headack/" : "ack/") + cmd) done(text === "ok" ? { ok: true } : { ok: false, why: "refused", code: text });
    });
    if (head) conn.sendHead?.(cmd, payload); else conn.send(cmd, payload);
  });
}

const CODE_PL: Record<string, string> = {
  ESP_ERR_NOT_ALLOWED: "funkcja jest wyłączona albo niedozwolona",
  ESP_ERR_INVALID_STATE: "robot nie może tego teraz zrobić",
  ESP_ERR_INVALID_ARG: "nieprawidłowa wartość",
  ESP_ERR_NOT_SUPPORTED: "robot nie zna tej komendy, stare oprogramowanie?",
};

/** Powod niepowodzenia dla czlowieka; codes = znaczenia wlasciwe dla komendy. */
export function failText(r: CommandResult, codes: Record<string, string> = {}): string {
  if (r.ok) return "";
  if (r.why === "offline") return "brak połączenia z serwerem";
  if (r.why === "timeout") return "robot nie odpowiedział";
  return codes[r.code] ?? CODE_PL[r.code] ?? r.code;
}

/** Odmowy pompki (flora_pump_run_ms). */
export const PUMP_CODES: Record<string, string> = {
  ESP_ERR_INVALID_STATE: "pompka odpoczywa, spróbuj za minutę",
  ESP_ERR_NO_MEM: "limit dobowy pompki wyczerpany",
  ESP_ERR_NOT_FOUND: "zbiornik jest pusty",
};
