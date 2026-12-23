/**
 * Polaczenie z brokerem po WebSocket. Jedna subskrypcja <base>/#, kazda
 * wiadomosc trafia do store i do modelu mapy. Komendy: <base>/cmd/<nazwa>
 * do bryly, <base>/headcmd/<nazwa> wlasnym polaczeniem glowicy.
 */
import { connect, type MqttClient } from "mqtt";
import { DriveControl } from "./drive";
import { MapModel } from "./map";
import { SeriesStore } from "./series";
import { createRobotStore, ingest, type RobotStore } from "./store";

export interface ConnectOptions { url: string; base: string; user?: string; pass?: string }

/** Numer seryjny ("fl-k7m3xq") albo pelny prefiks tematow ("sim/robot1") -> prefiks. */
export function robotBase(s: string): string {
  const t = s.trim().replace(/\/+$/, "");
  return t.includes("/") ? t : "flora/" + t.toLowerCase();
}
/** Prefiks -> to, co widzi czlowiek: sam numer, gdy prefiks jest zwykly. */
export const robotName = (base: string) => base.replace(/^flora\//, "");

/** Bledy, ktorych ponawianie nic nie da - tylko zasmieca log brokera. */
const AUTH_ERROR = /not authori[sz]ed|bad user/i;

export class FloraConnection {
  private client: MqttClient | null = null;
  private base = "";
  private rawListeners = new Set<(rel: string, text: string) => void>();
  private connectListeners = new Set<() => void>();

  constructor(private store: RobotStore, private map: MapModel, private series?: SeriesStore) {}

  connect(o: ConnectOptions): void {
    this.client?.end(true);
    this.base = o.base.replace(/\/+$/, "");
    this.store.setState({ conn: "connecting", connError: "" });

    const c = connect(o.url, {
      reconnectPeriod: 2000,
      connectTimeout: 5000,
      ...(o.user ? { username: o.user, password: o.pass ?? "" } : {}),
    });
    this.client = c;
    c.on("connect", () => {
      this.store.setState({ conn: "connected", connError: "" });
      c.subscribe(this.base + "/#");
      for (const cb of this.connectListeners) cb();
    });
    c.on("error", (e) => {
      this.store.setState({ connError: e.message });
      if (AUTH_ERROR.test(e.message)) c.end(true);
    });
    c.on("close", () => {
      if (this.client === c) this.store.setState({ conn: "disconnected" });
    });
    c.on("message", (topic, payload) => {
      if (!topic.startsWith(this.base + "/")) return;
      const rel = topic.slice(this.base.length + 1);
      const text = payload.toString();
      ingest(this.store, rel, text);
      let parsed: unknown = null;
      if (text !== "") { try { parsed = JSON.parse(text); } catch { parsed = undefined; } }
      if (parsed !== undefined) {
        this.map.ingest(rel, parsed);
        this.series?.ingest(rel, parsed);
      }
      for (const cb of this.rawListeners) cb(rel, text);
    });
  }

  disconnect(): void {
    this.client?.end(true);
    this.client = null;
    this.store.setState({ conn: "disconnected" });
  }

  get connected(): boolean { return this.client?.connected ?? false; }

  /** Komenda do bryly: cmd/<nazwa>. Bez polaczenia przepada (jak w starym panelu). */
  send(cmd: string, payload: string | number = ""): void {
    if (this.client?.connected) this.client.publish(this.base + "/cmd/" + cmd, String(payload));
  }

  /** Komenda do glowicy jej wlasnym polaczeniem: headcmd/<nazwa>. */
  sendHead(cmd: string, payload: string | number = ""): void {
    if (this.client?.connected) this.client.publish(this.base + "/headcmd/" + cmd, String(payload));
  }

  /** Komenda do modulu kamery przeszkod: camcmd/<nazwa>. Dziala, gdy ma wlaczone WiFi. */
  sendCam(cmd: string, payload: string | number = ""): void {
    if (this.client?.connected) this.client.publish(this.base + "/camcmd/" + cmd, String(payload));
  }

  /** Kazda surowa wiadomosc (log surowy w zakladce Logi). */
  onRaw(cb: (rel: string, text: string) => void): () => void {
    this.rawListeners.add(cb);
    return () => this.rawListeners.delete(cb);
  }

  /** Po kazdym (ponownym) polaczeniu - np. wyrownanie mocy z suwakiem. */
  onConnect(cb: () => void): () => void {
    this.connectListeners.add(cb);
    return () => this.connectListeners.delete(cb);
  }
}

export interface Flora {
  store: RobotStore;
  map: MapModel;
  series: SeriesStore;
  conn: FloraConnection;
  drive: DriveControl;
}

/** Wszystko polaczone, gotowe dla klienta (panel albo apka). */
export function createFlora(): Flora {
  const store = createRobotStore();
  const map = new MapModel();
  const series = new SeriesStore();
  const conn = new FloraConnection(store, map, series);
  const drive = new DriveControl((cmd, p) => conn.send(cmd, p));
  return { store, map, series, conn, drive };
}
