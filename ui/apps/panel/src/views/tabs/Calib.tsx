import { LEVEL_CAL_STATUS, MAG_CAL_STATUS } from "@flora/core";
import { useState } from "react";
import { ArmedButton, Card, NumField, Sparkline } from "../../components/ui";
import { flora, useRobot } from "../../flora";

const PID_KEYS = [
  ["pid_kp", "kp", "0.01"], ["pid_ki", "ki", "0.01"], ["pid_kd", "kd", "0.001"],
  ["pid_kff", "kff", "0.01"], ["pid_ks", "ks", "0.5"], ["pid_acc", "acc", "50"], ["pid_vmax", "vmax", "10"],
] as const;

function Pid() {
  const cfg = useRobot((s) => s.data["config_drive"]);
  const [v, setV] = useState("150");
  const [ms, setMs] = useState("2000");
  return (
    <Card title="PID predkosci" topic="tele/pid" kind="state">
      <div className="row" style={{ marginTop: 0 }}>
        tryb
        <button className={cfg?.drive_mode === "pwm" ? "on" : ""} onClick={() => flora.conn.send("config/drive_mode", "pwm")}>pwm</button>
        <button className={cfg?.drive_mode === "pid" ? "on" : ""} onClick={() => flora.conn.send("config/drive_mode", "pid")}>pid</button>
      </div>
      <div className="row">
        {PID_KEYS.map(([k, l, step]) => (
          <label key={k} className="inl">{l}
            <NumField value={cfg?.[k]} step={step} width={64} onCommit={(x) => flora.conn.send("config/" + k, x)} />
          </label>
        ))}
      </div>
      <div className="row">
        skok <input type="number" value={v} onChange={(e) => setV(e.target.value)} style={{ width: 64 }} /> mm/s
        <input type="number" value={ms} onChange={(e) => setMs(e.target.value)} style={{ width: 64 }} /> ms
        <button onClick={() => flora.conn.send("pid_step", v + " " + ms)}>skok</button>
      </div>
      <p className="note">
        Pole wysyla sie po zmianie (Enter albo wyjscie z pola). Dane plyna tylko przy jezdzie w trybie pid.
        Wykresy: niebieski = zadana, pomaranczowy = pomiar; gora lewe, dol prawe kolo.</p>
      <Sparkline topic="tele/pid" fields={["sp_l", "v_l"]} />
      <Sparkline topic="tele/pid" fields={["sp_r", "v_r"]} />
    </Card>
  );
}

function PumpIna() {
  const [ml, setMl] = useState("");
  const [amps, setAmps] = useState("");
  return (
    <Card title="Pompka i INA226" topic="config_cal">
      <div className="row" style={{ marginTop: 0 }}>
        pompka: <button onClick={() => flora.conn.send("pump", "10000")}>pompuj 10 s</button>
        zmierzone <input type="number" value={ml} onChange={(e) => setMl(e.target.value)} style={{ width: 70 }} /> ml
        <button onClick={() => ml && flora.conn.send("pump_cal", ml)}>zapisz</button>
      </div>
      <div className="row">
        INA226: multimetr <input type="number" step="0.001" value={amps} onChange={(e) => setAmps(e.target.value)} style={{ width: 70 }} /> A
        <button onClick={() => amps && flora.conn.send("ina_cal", amps)}>zapisz</button>
      </div>
      <p className="note">INA226: prad &gt;= 0,3 A, dziala po restarcie.</p>
    </Card>
  );
}

/* Obie kalibracje ruszaja robotem - start wymaga podwojnego klikniecia. */
function TrackCal() {
  const [n, setN] = useState("3");
  return (
    <Card title="Rozstaw kol" topic="tele/track_cal">
      <div className="row" style={{ marginTop: 0 }}>
        obrotow <input type="number" min={1} max={10} value={n} onChange={(e) => setN(e.target.value)} style={{ width: 56 }} />
        <ArmedButton danger={false} label="obracaj w miejscu" onConfirm={() => flora.conn.send("track_cal", n)} />
      </div>
      <p className="note">Robot obraca sie N razy w lewo, potem N w prawo (1-10). Wynik do NVS (track_mm).
        Po kalibracji magnetometru i kol.</p>
    </Card>
  );
}

function WheelCal() {
  const [go, setGo] = useState("3000");
  const [tape, setTape] = useState("");
  return (
    <Card title="Kola (srednica i roznica)" topic="tele/wheel_cal">
      <div className="row" style={{ marginTop: 0 }}>
        1. <input type="number" value={go} onChange={(e) => setGo(e.target.value)} style={{ width: 70 }} /> mm
        <ArmedButton danger={false} label="zaznacz start i jedz" onConfirm={() => flora.conn.send("wheel_cal", "go " + go)} />
      </div>
      <div className="row">
        2. tasma <input type="number" value={tape} onChange={(e) => setTape(e.target.value)} style={{ width: 70 }} /> mm
        <button onClick={() => tape && flora.conn.send("wheel_cal", tape)}>zapisz</button>
      </div>
      <p className="note">Robot jedzie prosto o zadana droge (1000-10000 mm z odometrii). Potem zmierz tasma
        odleglosc start-koniec i zapisz: wheel_mm i wheel_ratio do NVS. Na docelowym podlozu, z woda.</p>
    </Card>
  );
}

export function CalibTab() {
  const mag = useRobot((s) => s.data["head/mag_cal"] as { cal_status?: number } | undefined);
  const lvl = useRobot((s) => s.data["head/level_cal"] as { lvl_status?: number } | undefined);
  return (
    <div className="grid">
      <div className="subhead">Glowica <span className="muted">komendy ida cmd/ do bryly i dalej UART, wynik wraca z retain</span></div>
      <Card title="Magnetometr i zyro" topic="head/mag_cal">
        <div className="row" style={{ marginTop: 0 }}>
          <ArmedButton danger={false} label="kalibruj (obrot robota 40 s)" onConfirm={() => flora.conn.send("mag_cal", "auto 40")} />
          <button onClick={() => flora.conn.send("mag_cal", "manual 60")}>kalibruj (recznie 60 s)</button>
          <button onClick={() => flora.conn.send("head_gyro_cal", "1")}>kalibruj zyro</button>
        </div>
        <p className="note">Najpierw poziom (karta obok). Z dala od aut, stali i zbrojonego betonu.
          Recznie: 2-3 pelne obroty wokol pionu. Zyro: robot nieruchomo 2 s.</p>
        {mag?.cal_status !== undefined && (
          <div className={"summary " + (mag.cal_status === 0 ? "ok" : "bad")}>
            ostatni wynik: {MAG_CAL_STATUS[mag.cal_status] ?? mag.cal_status}</div>
        )}
      </Card>
      <Card title="Poziom" topic="head/level_cal">
        <div className="row" style={{ marginTop: 0 }}>
          <ArmedButton danger={false} label="poziom (auto, obrot 180)" onConfirm={() => flora.conn.send("level_cal", "auto")} />
          <button onClick={() => flora.conn.send("level_cal", "flat")}>poziom (plasko)</button>
        </div>
        <p className="note">Robic PRZED magnetometrem.</p>
        {lvl?.lvl_status !== undefined && (
          <div className={"summary " + (lvl.lvl_status === 0 ? "ok" : lvl.lvl_status === 3 ? "warn" : "bad")}>
            ostatni wynik: {LEVEL_CAL_STATUS[lvl.lvl_status] ?? lvl.lvl_status}</div>
        )}
      </Card>
      <Card title="Magnetometr na zywo" topic="head/mag">
        <p className="note" style={{ margin: 0 }}>Podglad w trakcie kalibracji: mag_collecting, pole poziome.</p>
        <Sparkline topic="head/mag" fields={["field_h_ut"]} />
      </Card>

      <div className="subhead">Bryla</div>
      <PumpIna />
      <Pid />
      <Card title="Parametry nawigacji" topic="config_nav" />
      <TrackCal />
      <WheelCal />
    </div>
  );
}
