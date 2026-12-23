/**
 * Zmiana WiFi robota. Najpierw zapis w obu jednostkach, potem restart obu:
 * dopoki nic nie wystartowalo ponownie, nieudany zapis niczego nie psuje.
 * Zle dane nie odcinaja robota - wraca do ostatniej dzialajacej sieci
 * (flora_net.c), a raport "net" mowi, gdzie jest naprawde.
 */
import { command, type CommandResult } from "./command";
import type { FloraConnection } from "./connection";
import type { RobotState, RobotStore } from "./store";
import type { NetReport, WifiAp, WifiScan } from "./topics";

/** Najgorszy start bryly: 20-50 s na kazda siec z listy, potem maszt i glowica. */
export const WIFI_WAIT_MS = 240_000;

const bytes = (s: string) => encodeURIComponent(s).replace(/%[0-9A-F]{2}/g, "x").length;

function ssidProblem(ssid: string): string | null {
  if (!ssid) return "Wpisz nazwę sieci.";
  if (bytes(ssid) > 32) return "Nazwa sieci jest za długa.";
  /* Robot ucina spacje z konca, a "-" znaczy u niego "skasuj ustawienie". */
  if (/\s$/.test(ssid) || ssid === "-") return "Robot nie obsłuży takiej nazwy sieci.";
  return null;
}

/** Blad w danych albo null. Limity jak w hub_config.c i WPA2. */
export function wifiProblem(ssid: string, pass: string): string | null {
  try {
    const e = ssidProblem(ssid);
    if (e) return e;
    if (bytes(pass) < 8) return "Hasło WiFi ma co najmniej 8 znaków.";
    if (bytes(pass) > 63 && !/^[0-9a-f]{64}$/i.test(pass)) return "Hasło jest za długie.";
    if (/\s$/.test(pass)) return "Robot nie obsłuży hasła ze spacją na końcu.";
  } catch { return "Nieprawidłowe znaki."; }
  return null;
}

/**
 * Czy glowica zmieni siec razem z bryla: yes, offline (zostanie w starej),
 * old = firmware bez powrotu do poprzedniej sieci, zle haslo by ja odcielo.
 */
export type HeadWifi = "yes" | "offline" | "old";
export function headWifi(s: Pick<RobotState, "headStatus" | "data">): HeadWifi {
  if (s.headStatus !== "online") return "offline";
  return s.data["headnet"] ? "yes" : "old";
}

export type WifiPhase = "save" | "reboot" | "wait";
export type WifiResult =
  /** Bryla w nowej sieci; head: null = glowicy nie zmieniano. */
  | { ok: true; hub: NetReport; head: NetReport | "missing" | null }
  /** Komenda nie przeszla. saved = w ktorejs jednostce sa juz nowe dane. */
  | { ok: false; why: "command"; unit: "hub" | "head"; r: CommandResult; saved: boolean }
  /** Robot wrocil, ale do innej sieci. */
  | { ok: false; why: "fallback"; hub: NetReport }
  | { ok: false; why: "missing" };

type Conn = Pick<FloraConnection, "connected" | "send" | "sendHead" | "onRaw">;

/** Czeka na raport z nowego startu (inne id niz przed restartem). */
function newReport(store: RobotStore, topic: "net" | "headnet", before: string | undefined, ms: number): Promise<NetReport | null> {
  return new Promise((resolve) => {
    const pick = (s: RobotState) => { const n = s.data[topic]; return n && n.id !== before ? n : null; };
    const done = (n: NetReport | null) => { clearTimeout(timer); off(); resolve(n); };
    const timer = setTimeout(() => done(null), ms);
    const off = store.subscribe((s) => { const n = pick(s); if (n) done(n); });
    const now = pick(store.getState());
    if (now) done(now);
  });
}

export async function changeWifi(
  conn: Conn, store: RobotStore, ssid: string, pass: string,
  onPhase: (p: WifiPhase) => void = () => {}, waitMs = WIFI_WAIT_MS, ackMs?: number,
): Promise<WifiResult> {
  const s0 = store.getState();
  const withHead = headWifi(s0) === "yes";
  const hubId = s0.data["net"]?.id, headId = s0.data["headnet"]?.id;

  onPhase("save");
  let saved = false;
  for (const unit of withHead ? (["head", "hub"] as const) : (["hub"] as const)) {
    for (const [key, value] of [["wifi_ssid", ssid], ["wifi_pass", pass]] as const) {
      const r = await command(conn, "config/" + key, value, ackMs, unit === "head");
      if (!r.ok) return { ok: false, why: "command", unit, r, saved };
      saved = true;
    }
  }

  onPhase("reboot");
  /* Glowica pierwsza: restart bryly odcina jej zasilanie masztu. */
  for (const unit of withHead ? (["head", "hub"] as const) : (["hub"] as const)) {
    const r = await command(conn, "reboot", "1", ackMs, unit === "head");
    /* Bez glowicy idziemy dalej: i tak wystartuje od nowa razem z masztem. */
    if (!r.ok && unit === "hub") return { ok: false, why: "command", unit, r, saved };
  }

  onPhase("wait");
  const until = Date.now() + waitMs;
  const hub = await newReport(store, "net", hubId, waitMs);
  if (!hub) return { ok: false, why: "missing" };
  if (hub.src !== "nvs") return { ok: false, why: "fallback", hub };
  const head = withHead ? (await newReport(store, "headnet", headId, Math.max(0, until - Date.now()))) ?? "missing" : null;
  return { ok: true, hub, head };
}

/** Skan trwa 2-3 s, reszta to zapas na slabe lacze. */
export const SCAN_WAIT_MS = 15_000;

export type ScanResult =
  | { ok: true; aps: WifiAp[] }
  /** old = firmware bez skanu; failed = skan nieudany albo brak wyniku. */
  | { ok: false; why: "old" | "failed" };

/** Do pokazania: najmocniejsze pierwsze. Nazwa nie w UTF-8 wrocilaby do robota zmieniona. */
export const usableAps = (aps: WifiAp[]) => aps.filter((a) => !a.ssid.includes("\uFFFD") && !ssidProblem(a.ssid))
  .sort((a, b) => Number(b.ok) - Number(a.ok) || b.rssi - a.rssi);

/** Sieci, ktore widzi robot (iPhone nie podaje apkom swojej listy). Najmocniejsze pierwsze. */
export async function scanWifi(conn: Conn, waitMs = SCAN_WAIT_MS, ackMs?: number): Promise<ScanResult> {
  let finish: (s: WifiScan | null) => void = () => {};
  const result = new Promise<WifiScan | null>((resolve) => { finish = resolve; });
  const timer = setTimeout(() => finish(null), waitMs);
  /* Nasluch przed komenda, zeby szybki wynik nie przepadl. */
  const off = conn.onRaw((rel, text) => {
    if (rel !== "wifi_scan") return;
    try { finish(JSON.parse(text) as WifiScan); } catch { finish(null); }
  });
  try {
    const r = await command(conn, "wifi_scan", "1", ackMs);
    if (!r.ok) return { ok: false, why: r.why === "refused" && r.code === "ESP_ERR_NOT_SUPPORTED" ? "old" : "failed" };
    const s = await result;
    if (!s?.aps) return { ok: false, why: "failed" };
    return { ok: true, aps: usableAps(s.aps) };
  } finally { clearTimeout(timer); off(); }
}

export const signalText = (rssi: number) => (rssi >= -60 ? "mocny sygnał" : rssi >= -72 ? "średni sygnał" : "słaby sygnał");

const FAIL_PL: Record<NetReport["fail"], string> = {
  none: "", no_ap: "nie widzi tej sieci (sprawdź nazwę, robot obsługuje tylko 2,4 GHz)",
  auth: "sieć odrzuciła hasło", wifi: "nie udało się połączyć z siecią",
  broker: "sieć działa, ale robot nie dostał się przez nią do serwera",
};
export const wifiFailText = (fail: NetReport["fail"]) => FAIL_PL[fail] || FAIL_PL.wifi;
/** Czemu robot nie jest w sieci z ustawien; "" = jest. */
export const netFailText = (n: NetReport) => (n.src === "nvs" ? "" : wifiFailText(n.fail));
