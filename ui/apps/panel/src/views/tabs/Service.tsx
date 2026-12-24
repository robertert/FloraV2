import { useState } from "react";
import { ArmedButton, Card, OtaProgress } from "../../components/ui";
import { flora, useRobot } from "../../flora";

/* Klucze z podpowiedzi - pole przyjmuje tez inne (hub_config.h, hub_params.h, hub_autocfg.h). */
const CFG_KEYS = [
  "mqtt_uri", "wifi_ssid", "wifi_pass", "mqtt_user", "mqtt_pass", "soil_dry", "soil_wet", "track_mm",
  "wheel_mm", "wheel_ratio", "cam_x_mm", "cam_y_mm", "cam_yaw_deg", "cam_h_mm", "tag_h_mm",
  "site_lat", "site_lon", "mag_decl",
];
/* Dowolna komenda cmd/<nazwa> (lista w hub/main/hub_remote.c, on_cmd). */
const CMDS = [
  "track_cal", "scan", "tag", "pose_reset", "mag_cal", "level_cal", "wheel_cal", "head_gyro_cal", "goto",
  "turn", "area", "mission", "water", "pump", "mast", "sonar", "stall_clear", "cams", "rec",
];
const HEAD_CFG = ["mqtt_pass", "mqtt_uri", "mqtt_user", "wifi_ssid", "wifi_pass"];

/** Blad walidacji po stronie panelu - pokazany tam, gdzie ack z robota. */
function localError(text: string) {
  flora.store.setState({ lastAck: { cmd: "panel", text, head: false, ok: false, t: Date.now() } });
}

function BodyConfig() {
  const [key, setKey] = useState("");
  const [val, setVal] = useState("");
  const [lvl, setLvl] = useState("");
  const [cmd, setCmd] = useState("");
  const [arg, setArg] = useState("");
  return (
    <Card title="Ustawienia bryly (NVS)" topic="config" kind="state">
      <div className="row">
        <input list="cfg-keys" value={key} onChange={(e) => setKey(e.target.value)} placeholder="klucz" style={{ width: 120 }} autoComplete="off" />
        <datalist id="cfg-keys">{CFG_KEYS.map((k) => <option key={k} value={k} />)}</datalist>
        <input value={val} onChange={(e) => setVal(e.target.value)} style={{ width: 150 }} />
        <button onClick={() => {
          if (key.trim() && val.trim()) { flora.conn.send("config/" + key.trim(), val.trim()); setVal(""); }
        }}>zapisz</button>
      </div>
      <div className="row">
        <input value={lvl} onChange={(e) => setLvl(e.target.value)} placeholder="flora_sonar D" style={{ width: 130 }}
               title="tag i poziom: <tag|*> <E|W|I|D|V>" autoComplete="off" />
        <button onClick={() => /^\S+ [EWIDV]$/.test(lvl.trim()) ? flora.conn.send("log", lvl.trim())
          : localError("log bryly: podaj tag i poziom, np. flora_sonar D albo * I")}>poziom logow</button>
      </div>
      <div className="row">
        <input list="cmd-names" value={cmd} onChange={(e) => setCmd(e.target.value)} placeholder="komenda" style={{ width: 110 }} autoComplete="off" />
        <datalist id="cmd-names">{CMDS.map((c) => <option key={c} value={c} />)}</datalist>
        <input value={arg} onChange={(e) => setArg(e.target.value)} placeholder="wartosc, np. 3" style={{ width: 120 }} autoComplete="off" />
        <button onClick={() => /^[a-z_/0-9]+$/.test(cmd.trim()) ? flora.conn.send(cmd.trim(), arg.trim())
          : localError("komenda: podaj nazwe, np. track_cal")}>wyslij</button>
      </div>
      <div className="row"><ArmedButton label="restart bryly" onConfirm={() => flora.conn.send("reboot", "1")} /></div>
      <p className="note">Siec i broker dzialaja po restarcie. Zly adres nie odetnie robota: wroci do ustawien
        wkompilowanych. Wartosc "-" kasuje ustawienie. Przelaczniki i parametry automatyki: zakladka Automatyka.</p>
    </Card>
  );
}

function Ota({ head }: { head: boolean }) {
  const [ver, setVer] = useState("");
  const prefix = head ? "head-v" : "hub-v";
  const send = head ? flora.conn.sendHead.bind(flora.conn) : flora.conn.send.bind(flora.conn);
  return (
    <Card title={head ? "OTA glowicy" : "OTA bryly"} topic={head ? "head/ota" : "tele/ota"} kind="state">
      <OtaProgress topic={head ? "head/ota" : "tele/ota"} />
      <div className="row"><ArmedButton danger={false} label={head ? "aktualizuj glowice do najnowszej" : "aktualizuj do najnowszej"}
        onConfirm={() => send("ota", "latest")} /></div>
      <div className="row">
        <input value={ver} onChange={(e) => setVer(e.target.value)} placeholder={prefix + "1.2.0"} style={{ width: 120 }} autoComplete="off" />
        <ArmedButton danger={false} label="zainstaluj" onConfirm={() => {
          const v = ver.trim();
          if (new RegExp("^" + prefix + "\\d+\\.\\d+\\.\\d+$").test(v)) send("ota", v);
          else localError("ota: zly format wersji, np. " + prefix + "1.2.0");
        }} />
      </div>
      <p className="note">{head ? "Wersje glowicy to tagi head-v..., komenda idzie wlasnym WiFi glowicy."
        : "Naped i pompka musza stac. Robot pobiera z serwera, restartuje sie, a nowa wersja potwierdza sie sama po minucie polaczenia - inaczej wraca stara."}</p>
    </Card>
  );
}

function HeadSettings() {
  const [lvl, setLvl] = useState("");
  const [key, setKey] = useState(HEAD_CFG[0]!);
  const [val, setVal] = useState("");
  return (
    <Card title="Ustawienia glowicy">
      <div className="row" style={{ marginTop: 0 }}>
        <input value={lvl} onChange={(e) => setLvl(e.target.value)} placeholder="slow D" style={{ width: 110 }} autoComplete="off" />
        <button onClick={() => /^\S+ [EWIDV]$/.test(lvl.trim()) ? flora.conn.sendHead("log", lvl.trim())
          : localError("log glowicy: podaj tag i poziom, np. slow D albo * I")}>poziom logow</button>
      </div>
      <div className="row">
        <select value={key} onChange={(e) => setKey(e.target.value)}>{HEAD_CFG.map((k) => <option key={k}>{k}</option>)}</select>
        <input value={val} onChange={(e) => setVal(e.target.value)} style={{ width: 120 }} />
        <button onClick={() => { if (val.trim()) { flora.conn.sendHead("config/" + key, val.trim()); setVal(""); } }}>zapisz</button>
      </div>
      <div className="row"><ArmedButton label="restart glowicy" onConfirm={() => flora.conn.sendHead("reboot", "1")} /></div>
      <p className="note">Ustawienia sieci dzialaja po restarcie glowicy, "-" kasuje.</p>
    </Card>
  );
}

function CamService() {
  const online = useRobot((s) => s.camStatus === "online");
  const [ver, setVer] = useState("");
  const [mm, setMm] = useState("");
  const [deg, setDeg] = useState("");
  const [lvl, setLvl] = useState("");
  return (
    <Card title="Modul kamery" topic="head/camota" kind="state">
      <OtaProgress topic="head/camota" />
      <div className="row">
        <span className={online ? "ok" : "muted"}>WiFi modulu: {online ? "polaczone" : "wylaczone"}</span>
        <button onClick={() => flora.conn.sendHead("cam_wifi", 1800)}>wlacz na 30 min</button>
        <button onClick={() => flora.conn.sendHead("cam_wifi", 0)}>wylacz</button>
      </div>
      <div className="row"><ArmedButton danger={false} label="aktualizuj modul do najnowszej"
        onConfirm={() => flora.conn.sendCam("ota", "latest")} /></div>
      <div className="row">
        <input value={ver} onChange={(e) => setVer(e.target.value)} placeholder="cam-v1.2.0" style={{ width: 120 }} autoComplete="off" />
        <ArmedButton danger={false} label="zainstaluj" onConfirm={() => {
          const v = ver.trim();
          if (/^cam-v\d+\.\d+\.\d+$/.test(v)) flora.conn.sendCam("ota", v);
          else localError("ota: zly format wersji, np. cam-v1.2.0");
        }} />
      </div>
      <div className="row">
        <input value={mm} onChange={(e) => setMm(e.target.value)} placeholder="wysokosc mm" style={{ width: 120 }} autoComplete="off" />
        <button onClick={() => { if (/^\d+$/.test(mm.trim())) flora.conn.sendCam("config/cam_h_mm", mm.trim()); }}>zapisz wysokosc kamery</button>
      </div>
      <div className="row">
        <input value={deg} onChange={(e) => setDeg(e.target.value)} placeholder="przod 0-359" style={{ width: 120 }} autoComplete="off" />
        <button onClick={() => { if (/^\d+$/.test(deg.trim())) flora.conn.sendCam("config/cam_fwd_deg", deg.trim()); }}>zapisz kierunek przodu</button>
      </div>
      <div className="row">
        <input value={lvl} onChange={(e) => setLvl(e.target.value)} placeholder="przeszkody I" style={{ width: 120 }} autoComplete="off" />
        <button onClick={() => { if (/^\S+ [EWIDV]$/.test(lvl.trim())) flora.conn.sendCam("log", lvl.trim()); }}>poziom logow</button>
        <ArmedButton label="restart modulu" onConfirm={() => flora.conn.sendCam("reboot", "1")} />
      </div>
      <p className="note">Najpierw wlacz WiFi i poczekaj ok. 20 s. Adres podgladu obrazu jest w Logach. Wysokosc i kierunek dzialaja po restarcie modulu.</p>
    </Card>
  );
}

export function ServiceTab() {
  const boot = useRobot((s) => s.data["tele/boot"]);
  return (
    <div className="grid">
      <div className="subhead">Bryla <span className="muted">komendy cmd/*</span></div>
      <BodyConfig />
      <Ota head={false} />
      <Card title="Start bryly" topic="tele/boot" kind="state">{!boot && <p className="note">po restarcie bryly</p>}</Card>
      <div className="subhead">Glowica <span className="muted">komendy headcmd/* - wlasnym WiFi glowicy, dzialaja tez bez UART</span></div>
      <Ota head />
      <HeadSettings />
      <Card title="Start glowicy" topic="head/boot" kind="state" />
      <div className="subhead">Modul kamery przeszkod <span className="muted">WiFi wlaczane na zadanie przez glowice, komendy camcmd/*</span></div>
      <CamService />
      <Card title="Start modulu" topic="head/camboot" kind="state" />
    </div>
  );
}
