/**
 * Bluetooth w telefonie: szukanie robota po numerze seryjnym i sparowane
 * polaczenie (Security 2). Protokol rozmowy jest w core/ble.ts.
 */
import type { BleLink } from "@flora/core";
import { TurboModuleRegistry } from "react-native";

/** W Expo Go nie ma modulu natywnego - apka ma tam dzialac bez Bluetootha. */
export const bleAvailable = TurboModuleRegistry.get("EspIdfProvisioning") !== null;

export type BleFail = "off" | "denied" | "unsupported" | "notfound" | "code" | "link";
export class BleError extends Error { constructor(readonly why: BleFail) { super(why); } }

export interface BleRobot extends BleLink { close(): void }

const SEARCHES = 4;         /* jedno szukanie w bibliotece trwa 5 s */
const sleep = (ms: number) => new Promise<void>((r) => setTimeout(r, ms));

/** Laczy i paruje. Rzuca BleError. cancelled() przerywa szukanie. */
export async function connectRobot(serial: string, code: string, cancelled: () => boolean): Promise<BleRobot> {
  if (!bleAvailable) throw new BleError("unsupported");
  /* Import dopiero tutaj: biblioteka bez modulu natywnego rzuca bledem. */
  const { ESPDevice, ESPProvisionManager, ESPSecurity, ESPTransport } =
    require("@orbital-systems/react-native-esp-idf-provisioning") as typeof import("@orbital-systems/react-native-esp-idf-provisioning");

  const radio = async () => {
    const s = await ESPProvisionManager.getBluetoothState();
    if (s === "poweredOff") throw new BleError("off");
    if (s === "unauthorized") throw new BleError("denied");
    if (s === "unsupported") throw new BleError("unsupported");
  };
  await radio();

  const dev = new ESPDevice({ name: serial, transport: ESPTransport.ble, security: ESPSecurity.secure2 });
  let done = false;
  /* Przy odmowie zgody albo wylaczeniu w trakcie biblioteka milczy bez konca. */
  const guard = (async (): Promise<never> => {
    for (;;) {
      await sleep(1000);
      if (done) return await new Promise<never>(() => {});
      if (cancelled()) { ESPProvisionManager.stopESPDevicesSearch(); throw new BleError("notfound"); }
      await radio();
    }
  })();
  const connect = async () => {
    for (let i = 1; ; i++) {
      try { return await dev.connect(code, null, "flora"); } catch (e) {
        const text = String((e as Error)?.message ?? e);
        if (/initialise session/i.test(text)) throw new BleError("code");
        if (!/given prefix|No ESP device/i.test(text)) throw new BleError("link");
        if (i >= SEARCHES || cancelled() || done) throw new BleError("notfound");
      }
    }
  };
  try { await Promise.race([connect(), guard]); }
  catch (e) { dev.disconnect(); throw e; }
  finally { done = true; }
  if (cancelled()) { dev.disconnect(); throw new BleError("notfound"); }
  return { ask: (path, text) => dev.sendData(path, text), close: () => dev.disconnect() };
}
