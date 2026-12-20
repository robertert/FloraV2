import {
  activityTile, alerts, batteryTile, headingTile, obstacleTile, silentStreams, soilTile,
  waterTile, weatherTile, type SectorKind,
} from "@flora/core";
import { RobotMap } from "../components/RobotMap";
import { Compass, Tile } from "../components/Tile";
import { useNow, useRobot } from "../flora";

const SECTOR_COLOR: Record<SectorKind, string> = {
  unknown: "var(--line)", clear: "rgba(63, 185, 80, .35)",
  near: "var(--bad)", mid: "var(--warn)", far: "var(--accent)",
};

/** Najwazniejsze na jednej stronie: kafelki, mapa, uwagi. */
export function Overview() {
  const data = useRobot((s) => s.data);
  const status = useRobot((s) => s.status);
  const soil = soilTile(data);
  const hdg = headingTile(data);
  const obs = obstacleTile(data);

  return (
    <div className="ovtab">
      <div className="ovtop">
        <Tile label="Robot" tile={activityTile(data, status)} topics={["tele/drive", "tele/pilot", "tele/mission"]} />
        <Tile label="Bateria" tile={batteryTile(data)} topics={["tele/power"]} />
        <Tile label="Wilgotnosc gleby" tile={soil} topics={["tele/soil"]}>
          <div className="tbar"><div style={{ width: (soil.pct ?? 0) + "%" }} /></div>
        </Tile>
        <Tile label="Woda" tile={waterTile(data)} topics={["tele/water"]} />
        <Tile label="Pogoda" tile={weatherTile(data)} topics={["head/weather"]} />
        <Tile label="Kurs" tile={hdg} topics={["head/attitude"]}>
          <Compass deg={hdg.deg} />
        </Tile>
        <Tile label="Przeszkody" tile={obs} topics={["tele/sonar", "head/obstacles"]}>
          <div className="sectors" title="kamera glowicy, od lewej do prawej">
            {obs.sectors.map((k, i) => <div key={i} style={{ background: SECTOR_COLOR[k] }} />)}
          </div>
        </Tile>
      </div>
      <div className="ovmain">
        <section className="card"><h2>Mapa</h2><RobotMap /></section>
        <section className="card"><h2>Uwagi</h2><Alerts /></section>
      </div>
    </div>
  );
}

function Alerts() {
  const now = useNow(1000);
  const data = useRobot((s) => s.data);
  const status = useRobot((s) => s.status);
  const connected = useRobot((s) => s.conn === "connected");
  const lastSeen = useRobot((s) => s.lastSeen);
  const list = alerts({ data, connected, status, silent: silentStreams(lastSeen, now) });
  return (
    <ul className="alerts">
      {list.length
        ? list.map((a) => <li key={a.text} className={a.level}>{a.text}</li>)
        : <li className="ok">wszystko w porzadku</li>}
    </ul>
  );
}
