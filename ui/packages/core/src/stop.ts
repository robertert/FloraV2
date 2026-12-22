/**
 * STOP wszystkiego. Samo cmd/drive stop nie wystarcza: misja wraca po 60 s
 * (HUB_MISSION_MANUAL_HOLD_S), a pompka pracuje dalej. Dlatego STOP wylacza
 * tez misje, pompke i - gdy wlasnie dawkuje - automatyczne podlewanie,
 * ktore inaczej zazadaloby kolejnej porcji.
 */
import { command, type CommandResult } from "./command";
import type { FloraConnection } from "./connection";
import type { DriveControl } from "./drive";
import type { AutoSwitch, TopicData } from "./topics";

export interface StopResult {
  /** Robot odebral STOP. */
  delivered: boolean;
  /** Przelaczniki, ktore STOP wylaczyl - do propozycji "wlacz ponownie". */
  disabled: AutoSwitch[];
  /** Czego robot odmowil. */
  failed: string[];
}

export function stopPlan(d: TopicData): { cmd: string; payload: string; disables?: AutoSwitch }[] {
  const out: { cmd: string; payload: string; disables?: AutoSwitch }[] = [];
  /* Nieznany stan misji (brak config_auto) traktujemy jak wlaczona. */
  const auto = d["config_auto"];
  if (!auto || auto.mission_en) out.push({ cmd: "mission", payload: "stop", disables: "mission_en" });
  if (d["tele/water"]?.state === "dosing") {
    out.push({ cmd: "config/water_en", payload: "0", disables: "water_en" });
  }
  out.push({ cmd: "pump", payload: "off" });
  return out;
}

/**
 * Dostarczenie potwierdza ack pompki, nie napedu: spozniony ack/drive po
 * poprzednim "fwd" wygladalby tak samo. Broker i robot trzymaja kolejnosc,
 * wiec ack komendy wyslanej PO "drive stop" znaczy, ze stop tez doszedl.
 */
export async function stopAll(
  conn: Pick<FloraConnection, "connected" | "send" | "onRaw">, drive: Pick<DriveControl, "stop">, d: TopicData,
): Promise<StopResult> {
  drive.stop();
  const plan = stopPlan(d);
  const res: CommandResult[] = await Promise.all(plan.map((p) => command(conn, p.cmd, p.payload)));
  const wasOn = (k: AutoSwitch) => !!d["config_auto"]?.[k];
  return {
    delivered: res.some((r) => r.ok || r.why === "refused"),
    disabled: plan.flatMap((p, i) => (p.disables && res[i]!.ok && wasOn(p.disables) ? [p.disables] : [])),
    failed: plan.flatMap((p, i) => { const r = res[i]!; return !r.ok && r.why === "refused" ? [p.cmd] : []; }),
  };
}
