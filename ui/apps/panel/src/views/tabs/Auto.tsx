/**
 * Automatyka bryly: przelaczniki z config_auto, stan modulow (straznik,
 * pilot, misja, podlewanie, energia) po ludzku plus surowe pola, i grupy
 * parametrow z hub_autocfg.c do edycji.
 */
import {
  AUTO_SWITCHES, ENERGY_PL, MISSION_FAULT_PL, MISSION_PL, PILOT_FAIL_PL, PILOT_PL, SWITCH_PL,
  WATER_PL, label,
} from "@flora/core";
import { Card, ParamCard } from "../../components/ui";
import { flora, useRobot } from "../../flora";

function Summary({ text, level = "" }: { text: string; level?: string }) {
  return text ? <div className={"summary " + level}>{text}</div> : null;
}

function Emergency() {
  return (
    <Card title="Awaryjnie">
      <div className="row" style={{ marginTop: 0 }}>
        <button className="danger big" onClick={() => { flora.drive.stop(); flora.conn.send("mission", "stop"); }}>
          STOP wszystko</button>
        <button onClick={() => flora.conn.send("mission", "stop")}>zatrzymaj misje</button>
        <button onClick={() => flora.conn.send("water", "reset")}>reset podlewania</button>
      </div>
      <p className="note">
        "STOP wszystko" zatrzymuje naped i wylacza misje (mission_en = 0, anuluje pilota).
        Reset podlewania zdejmuje zatrzask awarii (brak reakcji gleby, pompka) po usunieciu przyczyny.</p>
    </Card>
  );
}

function Switches() {
  const cfg = useRobot((s) => s.data["config_auto"]);
  return (
    <Card title="Przelaczniki" topic="config_auto" kind="state" kv={false}>
      {AUTO_SWITCHES.map((k) => {
        const v = cfg?.[k];
        return (
          <div key={k} className="switch">
            <span>{SWITCH_PL[k] ?? k}<br /><span className="muted small">{k}</span></span>
            <span className="seg">
              <button className={v === 1 ? "on" : ""} onClick={() => flora.conn.send("config/" + k, "1")}>wl</button>
              <button className={v === 0 ? "on" : ""} onClick={() => flora.conn.send("config/" + k, "0")}>wyl</button>
            </span>
          </div>
        );
      })}
      {!cfg && <p className="note">czekam na config_auto (retain)</p>}
    </Card>
  );
}

export function AutoTab() {
  const d = useRobot((s) => s.data);
  const sf = d["tele/safety"], pi = d["tele/pilot"], mi = d["tele/mission"], w = d["tele/water"], en = d["tele/energy"];

  const safety = !sf ? "" : !sf.en ? "wylaczony"
    : [sf.fwd ? "" : "przod zablokowany", sf.rev ? "" : "tyl zablokowany", sf.turn ? "" : "obrot zablokowany",
       sf.auto ? "" : "autonomia wstrzymana"].filter(Boolean).join(", ") || "wszystko dozwolone";
  const pilot = !pi ? "" : label(PILOT_PL, pi.state) +
    (pi.state === "failed" ? ": " + label(PILOT_FAIL_PL, pi.fail) : "") +
    (pi.state === "drive" || pi.state === "final" ? ", zostalo " + (pi.dist_mm / 1000).toFixed(2) + " m" : "");
  const mission = !mi ? "" : label(MISSION_PL, mi.state) +
    (mi.fault && mi.fault !== "none" ? ": " + label(MISSION_FAULT_PL, mi.fault) : "");
  const water = !w?.state ? "" : label(WATER_PL, w.state) + (w.fault && w.fault !== "none" ? " (awaria: " + w.fault + ")" : "");

  return (
    <div className="grid">
      <Emergency />
      <Switches />
      <Card title="Straznik napedu" topic="tele/safety">
        <Summary text={safety} level={sf && sf.en && (!sf.fwd || !sf.rev) ? "warn" : ""} />
      </Card>
      <Card title="Pilot" topic="tele/pilot">
        <Summary text={pilot} level={pi?.state === "failed" ? "warn" : ""} />
      </Card>
      <Card title="Misja" topic="tele/mission">
        <Summary text={mission} level={mi?.state === "fault" ? "bad" : ""} />
        <div className="row" style={{ marginTop: 0 }}>
          <button onClick={() => flora.conn.send("mission", "seek")}>szukaj miejsca</button>
          <button onClick={() => flora.conn.send("mission", "reset")}>reset misji</button>
        </div>
        <p className="note">Wymaga mission_en = 1, inaczej ack "ESP_ERR_NOT_ALLOWED".</p>
      </Card>
      <Card title="Podlewanie" topic="tele/water">
        <Summary text={water} level={w?.fault && w.fault !== "none" ? "bad" : ""} />
      </Card>
      <Card title="Energia" topic="tele/energy">
        <Summary text={en ? "tryb " + label(ENERGY_PL, en.mode) : ""}
                 level={en?.mode === "survival" ? "bad" : en?.mode === "save" ? "warn" : ""} />
      </Card>

      <div className="subhead">Parametry <span className="muted">cmd/config/&lt;klucz&gt;; zakres pilnuje bryla i odpowiada ack</span></div>
      <ParamCard title="Straznik" topic="config_guard" note="guard_mask: suma bitow 1 kamera, 2 sonary, 4 przechyl, 8 napiecie, 16 stare dane z glowicy (31 = wszystko). g_sonars: ktorych dalmierzy slucha, 1 A, 2 B, 4 C (7 = wszystkie). g_v_stop: stop jazdy ponizej tego napiecia [V]." />
      <ParamCard title="Pilot" topic="config_pilot" />
      <ParamCard title="Podlewanie" topic="config_water" />
      <ParamCard title="Szukanie miejsca" topic="config_seek" skip={["area"]} />
      <ParamCard title="Energia" topic="config_energy" />
      <ParamCard title="Bufor telemetrii" topic="config_spool" />
    </div>
  );
}
