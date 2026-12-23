/**
 * Konfiguracja robota przez Bluetooth: protokol z hub/main/hub_ble.h, bez
 * samego radia. Szyfrowanie i laczenie robi apka (BleLink).
 */
import type { NetReport, WifiAp } from "./topics";
import { usableAps, type ScanResult } from "./wifi";

/** Sparowane polaczenie: zapytanie do punktu koncowego i jego odpowiedz. */
export interface BleLink { ask(path: string, text: string): Promise<string> }

export interface BleInfo {
  serial: string; fw: string; ssid: string; wifi: boolean; server: boolean;
  join: "idle" | "busy" | "ok" | "failed"; fail: NetReport["fail"];
}

/* ---- naklejka ---- */
export interface Label { serial: string; code: string }

/** Tresc kodu QR: flora://dodaj?s=<numer>&k=<kod> (tools/factory/new_robot.py). */
export function parseLabel(text: string): Label | null {
  const q = /^flora:\/\/\/?dodaj\?(.+)$/i.exec(text.trim())?.[1];
  if (!q) return null;
  const get = (k: string) => new RegExp(`(?:^|&)${k}=([^&]*)`).exec(q)?.[1] ?? "";
  try {
    const l = { serial: decodeURIComponent(get("s")).toLowerCase(), code: decodeURIComponent(get("k")) };
    return labelProblem(l) ? null : l;
  } catch { return null; }
}

/** Blad w danych wpisanych recznie albo null. Limity jak w flora_id.c i hub_config.c. */
export function labelProblem({ serial, code }: Label): string | null {
  if (!/^[a-z0-9-]{3,20}$/.test(serial)) return "Numer seryjny wygląda tak: fl-k7m3xq.";
  if (!/^[\x21-\x7e]{8,16}$/.test(code)) return "Kod parowania ma od 8 do 16 znaków.";
  return null;
}

/* ---- rozmowa ---- */
const sleep = (ms: number) => new Promise<void>((r) => setTimeout(r, ms));

export const bleInfo = async (link: BleLink) => JSON.parse(await link.ask("flora-info", "?")) as BleInfo;

/** Sieci widziane przez robota. Rzuca tylko, gdy zerwie sie polaczenie. */
export async function bleScan(link: BleLink, stepMs = 500, tries = 40): Promise<ScanResult> {
  await link.ask("flora-scan", "start");
  const aps: WifiAp[] = [];
  for (let pos = 0, i = 0; i < tries; i++) {
    const r = JSON.parse(await link.ask("flora-scan", String(pos))) as { state: string; next: number; aps: WifiAp[] };
    if (r.state === "err") break;
    if (r.state === "busy") { await sleep(stepMs); continue; }
    aps.push(...r.aps);
    if (r.next < 0) return { ok: true, aps: usableAps(aps) };
    pos = r.next;
  }
  return { ok: false, why: "failed" };
}

export type BleJoinPhase = "wifi" | "server";
export type BleJoinResult =
  | { ok: true; info: BleInfo }
  /** Robot nie wszedl do sieci i wrocil do poprzedniej. */
  | { ok: false; why: "wifi"; info: BleInfo }
  /** W sieci jest i ja zapisal, ale nie widzi serwera. */
  | { ok: false; why: "server"; info: BleInfo }
  | { ok: false; why: "busy" | "arg" | "timeout" };

export async function bleJoin(
  link: BleLink, ssid: string, pass: string, onPhase: (p: BleJoinPhase) => void = () => {},
  stepMs = 1000, wifiTries = 90, serverTries = 90,
): Promise<BleJoinResult> {
  onPhase("wifi");
  const r = JSON.parse(await link.ask("flora-wifi", `${ssid}\n${pass}`)) as { ok?: boolean; err?: "arg" | "busy" };
  if (!r.ok) return { ok: false, why: r.err ?? "arg" };
  for (let wifi = 0, server = 0, errors = 0; wifi < wifiTries && server < serverTries;) {
    await sleep(stepMs);
    let info: BleInfo;
    /* Radio jest wspolne dla WiFi i Bluetooth: pojedyncze pytanie moze przepasc. */
    try { info = await bleInfo(link); errors = 0; } catch (e) { if (++errors >= 3) throw e; continue; }
    if (info.join === "failed") return { ok: false, why: "wifi", info };
    if (info.join !== "ok") { wifi++; continue; }
    if (info.server) return { ok: true, info };
    onPhase("server");
    if (++server >= serverTries) return { ok: false, why: "server", info };
  }
  return { ok: false, why: "timeout" };
}

/** Login do serwera dla apki albo null: firmware bez tego punktu lub robot bez hasla. */
export async function bleLogin(link: BleLink): Promise<{ user: string; pass: string } | null> {
  try {
    const [user, pass] = (await link.ask("flora-login", "?")).split("\n");
    return user && pass ? { user, pass } : null;
  } catch { return null; }
}
