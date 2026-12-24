/**
 * Jedna instancja rdzenia na cala apke, konto w peku kluczy i reguly
 * bezpieczenstwa jazdy niezalezne od ekranow.
 */
import { activityTile, createFlora, driveText, stopAll, type RobotState, type StopResult } from "@flora/core";
import * as SecureStore from "expo-secure-store";
import { useEffect, useState, useSyncExternalStore } from "react";
import { AppState } from "react-native";
import { useStore } from "zustand";
import { createStore } from "zustand/vanilla";

export const flora = createFlora();

/** code = kod parowania z naklejki, gdy robot byl dodany przez Bluetooth. */
export interface Account { url: string; base: string; user: string; pass: string; code?: string }
/** Serwer z flora_board.h; w trybie serwisowym mozna go zmienic. */
export const DEFAULT_ACCOUNT: Account = {
  url: "wss://vps-91a4a09b.vps.ovh.ca/mqtt", base: "flora/robot1", user: "panel", pass: "",
};
const KEY = "flora.account";

interface Session { ready: boolean; account: Account | null }
const session = createStore<Session>()(() => ({ ready: false, account: null }));
export const useSession = () => useStore(session);

/** Sam adres serwera wystarczy: "dom.example" -> "wss://dom.example/mqtt". */
export function normalizeUrl(s: string): string {
  const t = s.trim().replace(/\/+$/, "");
  return /^wss?:\/\//i.test(t) ? t : "wss://" + t + "/mqtt";
}

export async function restoreSession(): Promise<void> {
  let account: Account | null = null;
  try {
    const raw = await SecureStore.getItemAsync(KEY);
    if (raw) account = JSON.parse(raw) as Account;
  } catch { /* uszkodzony wpis = logowanie od nowa */ }
  session.setState({ ready: true, account });
  if (account) flora.conn.connect(account);
}

const save = (a: Account) => SecureStore.setItemAsync(KEY, JSON.stringify(a),
  { keychainAccessible: SecureStore.WHEN_UNLOCKED_THIS_DEVICE_ONLY });

/** Dane jednego robota nie moga zostac na ekranach drugiego. */
function clearRobot(): void {
  flora.map.reset();
  flora.store.setState({ data: {}, lastSeen: {}, logs: [], status: undefined, headStatus: undefined, lastAck: undefined });
}

/** Zapamietuje kod parowania przy koncie, zeby nie skanowac go drugi raz. */
export async function rememberCode(code: string): Promise<void> {
  const { account } = session.getState();
  if (!account || account.code === code) return;
  const a = { ...account, code };
  await save(a);
  session.setState({ account: a });
}

/** Zapisuje konto dopiero, gdy serwer je przyjal. Zwraca blad albo "". */
export async function logIn(a: Account): Promise<string> {
  const old = session.getState().account;
  flora.drive.stop();
  if (old && old.base !== a.base) clearRobot();
  flora.conn.connect(a);
  const err = await new Promise<string>((resolve) => {
    const done = (e: string) => { clearTimeout(timer); off(); resolve(e); };
    const timer = setTimeout(() => done("Serwer nie odpowiada. Sprawdź adres i internet."), 10_000);
    const off = flora.store.subscribe((s) => {
      if (s.conn === "connected") done("");
      else if (/not authori[sz]ed|bad user/i.test(s.connError)) done("Zły login albo hasło.");
    });
  });
  if (err) {
    flora.conn.disconnect();
    if (old) {
      if (old.base !== a.base) clearRobot();
      flora.conn.connect(old);
    }
    return err;
  }
  await save(a);
  session.setState({ account: a });
  return "";
}

export async function logOut(): Promise<void> {
  flora.drive.stop();
  flora.conn.disconnect();
  await SecureStore.deleteItemAsync(KEY);
  clearRobot();
  session.setState({ account: null });
}

/* ---- jazda nie przezywa wyjscia z apki ani zerwania ----
 * "inactive", nie "background": iOS zglasza background kilka sekund pozniej,
 * a do tego czasu robot jechalby dalej. */
let leftAt = 0;
AppState.addEventListener("change", (s) => {
  if (s !== "active") {
    if (flora.drive.active) flora.drive.stop();
    leftAt ||= Date.now();
    return;
  }
  /* Po dluzszym usypianiu gniazdo bywa martwe, a mqtt.js zauwazy to dopiero
   * po minucie. Laczymy od nowa, zeby STOP nie szedl w proznie. */
  const away = leftAt ? Date.now() - leftAt : 0;
  leftAt = 0;
  const { account } = session.getState();
  if (account && away > 10_000) flora.conn.connect(account);
});
flora.store.subscribe((s, prev) => {
  const lost = s.conn !== "connected" || (s.status !== prev.status && s.status !== "online");
  if (lost && flora.drive.active) flora.drive.stop();
});

/* ---- STOP ---- */
interface StopState { busy: boolean; result: StopResult | null }
const stop = createStore<StopState>()(() => ({ busy: false, result: null }));
export const useStop = () => useStore(stop);
export const clearStop = () => stop.setState({ result: null });
let stopSeq = 0;
/** Kazde nacisniecie wysyla od nowa, takze gdy poprzednie jeszcze czeka na ack. */
export async function pressStop(): Promise<void> {
  const seq = ++stopSeq;
  const before = stop.getState().result?.disabled ?? [];
  stop.setState({ busy: true });
  const r = await stopAll(flora.conn, flora.drive, flora.store.getState().data);
  if (seq !== stopSeq) return;
  stop.setState({ busy: false, result: { ...r, disabled: [...new Set([...before, ...r.disabled])] } });
}

/* ---- hooki ---- */
export function useRobot<T>(selector: (s: RobotState) => T): T {
  return useStore(flora.store, selector);
}

/** Stan robota i zegar co ms. Telemetria to ok. 40 wiadomosci/s - bez rysowania po kazdej. */
export function useSnapshot(ms = 250): RobotState & { now: number } {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const id = setInterval(() => setNow(Date.now()), ms);
    return () => clearInterval(id);
  }, [ms]);
  return { ...flora.store.getState(), now };
}

/** Opis recznej jazdy albo ""; napis, zeby joystick nie rysowal paska przy kazdym ruchu palca. */
export const useDriveText = () => useSyncExternalStore((cb) => flora.drive.subscribe(cb), () => driveText(flora.drive.wheels));

/* ---- strzalki czy joystick: wybor zostaje w telefonie ---- */
export type DriveMode = "arrows" | "stick";
const MODE_KEY = "flora.drive_mode";
const driveMode = createStore<{ mode: DriveMode }>()(() => ({ mode: "arrows" }));
export const useDriveMode = () => useStore(driveMode, (s) => s.mode);
export function setDriveMode(mode: DriveMode): void {
  flora.drive.stop();
  driveMode.setState({ mode });
  SecureStore.setItemAsync(MODE_KEY, mode).catch(() => {});
}
SecureStore.getItemAsync(MODE_KEY).then((m) => { if (m === "stick") driveMode.setState({ mode: m }); }).catch(() => {});

export const isOnline = (s: Pick<RobotState, "conn" | "status">) => s.conn === "connected" && s.status === "online";

/** Co robi robot; bez "0.00 m/s", gdy stoi. */
export function activity(s: RobotState) {
  const t = activityTile(s.data, s.status);
  return { ...t, sub: t.sub.filter((x) => !/^-?0[.,]00 m\/s$/.test(x)) };
}
