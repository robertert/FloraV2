import type { DriveDir } from "@flora/core";
import { useEffect, useState } from "react";
import { flora, useDriveDir, useRobot } from "../flora";

const BTN: { dir: DriveDir | "stop"; label: string; cls?: string }[] = [
  { dir: "fwd", label: "▲" },
  { dir: "left", label: "◀" },
  { dir: "stop", label: "STOP", cls: "danger" },
  { dir: "right", label: "▶" },
  { dir: "back", label: "▼" },
];

/** Sterowanie stale z boku: kierunki z dead-manem, moc, pompka, maszt, utyk. */
export function DriveControls() {
  const dir = useDriveDir();
  const [power, setPower] = useState(30);
  const stall = useRobot((s) => s.data["tele/drive"]?.stall);
  /* Na komputerze rozwiniete, na telefonie zwiniete pod pasek jazdy. */
  const [more] = useState(() => matchMedia("(min-width: 761px)").matches);

  /* Robot po restarcie wraca do domyslnej mocy - wyrownujemy z suwakiem
   * po kazdym polaczeniu. */
  useEffect(() => flora.conn.onConnect(() => flora.conn.send("drive_power", power)), [power]);

  const stalled = !!stall && stall !== "none";
  return (
    <section className="card action">
      <h2>Sterowanie</h2>
      <div className="controls">
        {BTN.map((b) => (
          <button key={b.dir} data-dir={b.dir}
                  className={[b.cls, dir === b.dir ? "on" : ""].filter(Boolean).join(" ")}
                  onClick={() => flora.drive.set(b.dir)}>{b.label}</button>
        ))}
      </div>
      <div className="row">
        moc <input type="range" min={0} max={100} value={power} style={{ width: 120 }}
                   onChange={(e) => setPower(Number(e.target.value))}
                   onPointerUp={() => flora.conn.send("drive_power", power)}
                   onKeyUp={() => flora.conn.send("drive_power", power)} />
        <span>{power}%</span>
      </div>
      <details className="more" open={more}>
        <summary>pompka, maszt, utyk</summary>
        <div className="row">
          <button onClick={() => flora.conn.send("pump", "on")}>pompka ON</button>
          <button onClick={() => flora.conn.send("pump", "off")}>pompka OFF</button>
        </div>
        <div className="row">
          <button onClick={() => flora.conn.send("mast", "on")}>maszt ON</button>
          <button onClick={() => flora.conn.send("mast", "off")}>maszt OFF</button>
        </div>
        <div className="row">
          <button className={stalled ? "danger" : ""} onClick={() => flora.conn.send("stall_clear", "1")}>kasuj utyk</button>
        </div>
        <p className="note">
          Kierunek dziala jak przelacznik: panel powtarza komende co 300 ms,
          robot staje sam po 1,5 s ciszy. Strzalki = kierunek, spacja = STOP.</p>
      </details>
    </section>
  );
}
