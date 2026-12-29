/**
 * Udawany robot do pracy nad panelem bez sprzetu. Publikuje telemetrie
 * w formatach z firmware (hub/main/hub_telemetry.c i reszta) na lokalny
 * broker i odpowiada ack/<cmd> na komendy.
 *
 *   mosquitto -c tools/mosquitto-sim.conf     (w drugim terminalu, z katalogu ui/)
 *   npm run fake                               [-- mqtt://host:port prefiks]
 *   panel: adres ws://localhost:19001, prefiks sim/robot1
 *
 * Wlasne porty (18830, 19001) i prefiks spoza "flora/": telegraf
 * (tools/telemetry/telegraf.conf) subskrybuje flora/+/tele/# z localhost:1883,
 * wiec udawane dane na zwyklym brokerze trafilyby do InfluxDB i Grafany.
 *
 * Robot jezdzi po okregu wokol palikow, co jakis czas ma utyk i pusty
 * zbiornik, zeby bylo widac uwagi. Z --stoi stoi spokojnie i czeka na komendy. Komendy cmd/drive i cmd/goto zmieniaja ruch.
 */
import { connect } from "mqtt";

const args = process.argv.slice(2).filter((a) => !a.startsWith("--"));
const oldFw = process.argv.includes("--stary-firmware");   /* bez raportu o sieci */
const url = args[0] ?? "mqtt://localhost:18830";
const base = (args[1] ?? "sim/robot1").replace(/\/+$/, "");
if (base.startsWith("flora/")) {
  console.error("fake-robot: prefiks flora/... trafilby do telemetrii (telegraf) - uzyj innego, np. sim/robot1");
  process.exit(1);
}
const c = connect(url, { will: { topic: base + "/status", payload: Buffer.from("offline"), retain: true, qos: 1 } });

const pub = (t: string, d: unknown, retain = false) =>
  c.publish(base + "/" + t, typeof d === "string" ? d : JSON.stringify(d), { retain });
const r1 = (v: number, n = 1) => Math.round(v * 10 ** n) / 10 ** n;
const noise = (a: number) => (Math.random() - 0.5) * 2 * a;

let t = 0;                     /* s od startu */
let manual: string | null = null;
let manualUntil = 0;
let goto: { x: number; y: number } | null = null;
let pose = { x: 0, y: 0, th: 0 };
let mastOn = true;
const AREA = [-1000, -2500, 4000, 2500];
let pilotEnd = "idle";         /* stan pilota po zakonczeniu jazdy */
const auto: Record<string, number> = { guard_en: 1, pilot_en: 1, water_en: 1, mission_en: 0, sleep_en: 0, mdd_key_en: 1 };
let pumpUntil = 0;             /* pompka pracuje do tej chwili */
let pumpEnd = -60;             /* koniec ostatniej pracy: 60 s przerwy jak w flora_pump */
let dayMl = 120;
let still = process.argv.includes("--stoi");   /* bez jazdy po okregu, utyku i pustego zbiornika */
let ota = -1;                  /* postep aktualizacji [%], -1 = brak */
const ML_S = 4.2;

/* WiFi jak w flora_net.c: dobre haslo to "dobrehaslo", siec "zasieg" jest niewidoczna.
 * Po restarcie jednostka wraca z raportem, czy weszla do nowej sieci. */
const OLD_WIFI = "sim-wifi";
const wifi: Record<string, { ssid: string; pass: string; ok: string }> = {
  net: { ssid: OLD_WIFI, pass: "dobrehaslo", ok: OLD_WIFI }, headnet: { ssid: OLD_WIFI, pass: "dobrehaslo", ok: OLD_WIFI },
};
function pubNet(topic: "net" | "headnet") {
  const w = wifi[topic]!;
  const fail = w.ssid === "zasieg" ? "no_ap" : w.pass !== "dobrehaslo" ? "auth" : "none";
  if (fail === "none") w.ok = w.ssid;
  pub(topic, { id: Math.random().toString(16).slice(2, 10), ssid: w.ok, want: w.ssid, src: fail === "none" ? "nvs" : "prev", fail }, true);
}
function reboot(topic: "net" | "headnet") {
  const st = topic === "net" ? "status" : "headstatus";
  setTimeout(() => pub(st, "offline", true), 500);
  setTimeout(() => { pub(st, "online", true); pubNet(topic); }, topic === "net" ? 6000 : 9000);
}
function setWifi(topic: "net" | "headnet", key: string, v: string): string {
  if (!v) return "ESP_ERR_INVALID_ARG";
  wifi[topic]![key === "wifi_ssid" ? "ssid" : "pass"] = v;
  return "ok";
}

c.on("connect", () => {
  console.log("fake-robot: polaczony z", url, "prefiks", base);
  c.subscribe([base + "/cmd/#", base + "/headcmd/#"]);
  pub("status", "online", true);
  if (!oldFw) { pubNet("net"); pubNet("headnet"); }
  pub("headstatus", "online", true);
  pub("config_tags/1", { x_mm: 3000, y_mm: 1500 }, true);
  pub("config_tags/2", { x_mm: 3000, y_mm: -1500 }, true);
  pub("config_tags/3", { x_mm: -500, y_mm: 0 }, true);
  pub("config_seek", { area: AREA, area_src: "manual" }, true);
  pub("config_nav", { cam_x_mm: 100, cam_y_mm: 0, cam_yaw_deg: -1.6, cam_h_mm: 830, tag_h_mm: 400,
    site_lat: 52.213, site_lon: 21.0 /* park w Warszawie */ }, true);
  pub("config_auto", auto, true);
  pub("config_guard", { guard_mask: 31, g_front_mm: 350, g_rear_mm: 300, g_tilt_deg: 20, g_v_stop: 11.8 }, true);
  pub("config_pilot", { p_vmax: 120, p_wmax: 25, p_tol_mm: 60, p_scan_stop: 0, p_scan_sigma: 0, p_scan_step: 50,
    p_scan_dwell: 7, p_avoid_n: 4, p_avoid_mm: 700 }, true);
  pub("config_water", { w_dry: 35, w_wet: 55, w_dose_ml: 50, w_soak_s: 600, w_day_ml: 500 }, true);
  pub("config_energy", { e_v_save: 12.6, e_v_surv: 12.2, e_night_s: 1800, e_day_s: 0 }, true);
  pub("config_spool", { spool_en: 1, spool_s: 60 }, true);
  pub("config_drive", { drive_mode: "pid", pid_kp: 0.8, pid_ki: 2.1, pid_kd: 0.01, pid_kff: 0.9, pid_ks: 12,
    pid_acc: 600, pid_vmax: 400 }, true);
  pub("config", { wifi_ssid: "sim-wifi", mqtt_uri: "mqtt://localhost:18830", mqtt_user: "", soil_dry: 2600, soil_wet: 1200 }, true);
  pub("config_cal", { pump_ml_s: 4.2, ina_shunt: 0.002, ina_shunt_active: 0.002 }, true);
  pub("tele/ota", { state: "idle", current: "hub-v1.4.0", to: "", err: "", pct: 0 }, true);
  pub("head/level_cal", { lvl_status: 0, step: 0, meas_pitch_deg: 1.2, meas_roll_deg: -0.4, off_pitch_deg: 1.1,
    off_roll_deg: -0.5 }, true);
  pub("head/mag_cal", { cal_status: 0, sectors: 12, samples: 480, off_x_ut: 3.1, off_y_ut: -7.2, off_z_ut: -40,
    axis_ratio: 1.08, rms_pct: 2.1, ref_h_ut: 19.9, ref_dip_deg: -66.6 }, true);
});

c.on("message", (topic, buf) => {
  if (topic.startsWith(base + "/headcmd/")) {
    const cmd = topic.slice(base.length + 9), v = buf.toString().trim();
    let r = "ok";
    if (cmd === "config/wifi_ssid" || cmd === "config/wifi_pass") r = setWifi("headnet", cmd.slice(7), v);
    else if (cmd === "reboot") reboot("headnet");
    console.log("headcmd/" + cmd, cmd.endsWith("_pass") ? "***" : JSON.stringify(v), "->", r);
    pub("headack/" + cmd, r);
    return;
  }
  const cmd = topic.slice(base.length + 5);
  const arg = buf.toString().trim();
  let res = "ok";
  if (cmd === "drive") {
    const known = /^(stop|fwd|back|left|right)$/.test(arg) || (!oldFw && /^-?\d+ -?\d+$/.test(arg));
    if (known) { manual = arg === "stop" ? null : arg; manualUntil = t + 1.5; } else res = "ESP_ERR_INVALID_ARG";
    goto = null;
  }
  else if (cmd === "goto" && arg === "stop") goto = null;
  else if (cmd === "goto") {
    const [x, y] = arg.split(/\s+/).map(Number);
    const m = 500;   /* HUB_AREA_MARGIN_MM */
    if (!Number.isFinite(x) || !Number.isFinite(y)) res = "ESP_ERR_INVALID_ARG";
    else if (!auto.pilot_en || x! < AREA[0]! + m || y! < AREA[1]! + m || x! > AREA[2]! - m || y! > AREA[3]! - m) res = "ESP_ERR_NOT_ALLOWED";
    else { goto = { x: x!, y: y! }; pilotEnd = "idle"; }
  } else if (cmd === "tag") {
    const [id, x, y] = arg.split(" ");
    if (x === "-") pub("config_tags/" + id, "", true);
    else if (Number.isFinite(Number(x)) && Number.isFinite(Number(y))) pub("config_tags/" + id, { x_mm: Number(x), y_mm: Number(y) }, true);
    else res = "ESP_ERR_INVALID_ARG";
  } else if (cmd === "mast") mastOn = arg === "on";
  else if (cmd === "pose_reset") pose = { x: 0, y: 0, th: 0 };
  else if (cmd.startsWith("config/") && cmd.slice(7) in auto) {
    if (arg === "0" || arg === "1") { auto[cmd.slice(7)] = Number(arg); pub("config_auto", auto, true); }
    else res = "ESP_ERR_INVALID_ARG";
  } else if (cmd === "mission") {
    if (arg === "stop") { auto.mission_en = 0; pub("config_auto", auto, true); }
    else if (!auto.mission_en) res = "ESP_ERR_NOT_ALLOWED";
  } else if (cmd === "pump") {
    if (arg === "off") { if (t < pumpUntil) { pumpUntil = t; pumpEnd = t; } }
    else {
      const ms = arg === "on" ? 10000 : arg.startsWith("ml ") ? Number(arg.slice(3)) / ML_S * 1000 : Number(arg);
      if (!(ms > 0)) res = "ESP_ERR_INVALID_ARG";
      else if (t < pumpUntil || t - pumpEnd < 60) res = "ESP_ERR_INVALID_STATE";
      else { pumpUntil = t + Math.min(ms, 10000) / 1000; pumpEnd = pumpUntil; dayMl += Math.min(ms, 10000) / 1000 * ML_S; }
    }
  } else if (cmd === "ota") ota = 0;
  else if (cmd === "config/wifi_ssid" || cmd === "config/wifi_pass") res = setWifi("net", cmd.slice(7), arg);
  else if (cmd === "wifi_scan" && oldFw) res = "ESP_ERR_NOT_SUPPORTED";
  else if (cmd === "wifi_scan") setTimeout(() => pub("wifi_scan", { aps: [
    { ssid: wifi.net!.ok, rssi: -48, ok: true }, { ssid: "Ogród \"dół\"", rssi: -66, ok: true },
    { ssid: "Kawiarnia", rssi: -58, ok: false }, { ssid: "sasiad", rssi: -81, ok: true }] }), 2500);
  else if (cmd === "reboot") reboot("net");
  console.log("cmd/" + cmd, cmd.endsWith("_pass") ? "***" : JSON.stringify(arg), "->", res);
  pub("ack/" + cmd, res);
});

const DT = 0.1;
setInterval(() => {
  t += DT;
  /* ruch: reczny > goto > okrag */
  let v = 0, w = 0;
  if (manual && t < manualUntil) {
    const words: Record<string, [number, number]> = { fwd: [100, 100], back: [-100, -100], left: [-100, 100], right: [100, -100] };
    const [l, r] = words[manual] ?? manual.split(" ").map(Number) as [number, number];
    v = (l + r) * 1.25;
    w = (r - l) * 0.3;
  } else if (goto) {
    const dx = goto.x - pose.x, dy = goto.y - pose.y, dist = Math.hypot(dx, dy);
    const err = ((Math.atan2(dy, dx) * 180 / Math.PI - pose.th + 540) % 360) - 180;
    if (dist < 50) { goto = null; pilotEnd = "done"; }
    else { w = Math.max(-60, Math.min(60, err * 2)); v = Math.abs(err) < 20 ? Math.min(250, dist) : 0; }
  } else if (!still) {
    v = 200; w = 360 / 60;   /* okrag w minute */
  }
  pose.th = (pose.th + w * DT + 360) % 360;
  pose.x += v * DT * Math.cos(pose.th * Math.PI / 180);
  pose.y += v * DT * Math.sin(pose.th * Math.PI / 180);
  const vl = v - w * 3.4, vr = v + w * 3.4;
  const stall = !still && t % 120 > 100 && t % 120 < 106 ? "left" : "none";
  const tank = still || t % 90 <= 70;

  /* 10 Hz */
  pub("head/attitude", { hdg_deg: r1((90 - pose.th + 360 + noise(1)) % 360, 2), sigma_deg: 2.1, rate_dps: r1(w, 2),
    pitch_deg: r1(2 + noise(0.5), 2), roll_deg: r1(-1 + noise(0.5), 2), q: 3, flags: 0, age_ms: 12 });

  /* 2 Hz */
  if (Math.round(t * 10) % 5 === 0) {
    const pose_ = (dx: number) => ({ x_mm: r1(pose.x + dx, 0), y_mm: r1(pose.y, 0), th_deg: r1(pose.th), b_deg: 0,
      sx_mm: 40, sy_mm: 40, sth_deg: 1.5, spos_mm: r1(60 + (t % 30) * 8, 0), src: 1,
      n_head: 0, n_sun: 0, n_tag: Math.floor(t / 7), n_rej: 1, n_rec: 0 });
    pub("tele/pose", pose_(0));
    pub("tele/pose_odom", pose_(80 + t));
    pub("tele/drive", { pwr_l: r1(vl / 5, 0), pwr_r: r1(vr / 5, 0), cnt_l: Math.round(t * 400), cnt_r: Math.round(t * 410),
      mm_l: r1(t * 200, 0), mm_r: r1(t * 205, 0), v_l_mm_s: r1(vl, 0), v_r_mm_s: r1(vr, 0), stall });
    const near = 400 + 300 * Math.sin(t / 5);
    pub("tele/sonar", { mm_a: r1(near + 50, 0), mm_b: 2100, mm_c: null, near_a: r1(near, 0), near_b: 2050, near_c: null,
      st_a: "ok", st_b: "ok", st_c: "echo", sonar_sel: "all", sound_m_s: 343.2 });
    pub("tele/safety", { en: !!auto.guard_en, fwd: !auto.guard_en || near > 300, rev: true, turn: true, auto: true, limit: 1,
      reasons: 0, front_mm: r1(near, 0), rear_mm: null });
    if (mastOn) {
      const cm = Array.from({ length: 16 }, (_, i) =>
        i < 2 ? 0 : Math.abs(i - 8 - 4 * Math.sin(t / 6)) < 2 ? Math.round(40 + 30 * Math.cos(t / 4)) : 254);
      pub("head/obstacles", { fov_deg: 62.2, valid: true, cm });
      const brg = ((Math.atan2(1500 - pose.y, 3000 - pose.x) * 180 / Math.PI) - pose.th + 540) % 360 - 180;
      pub("head/tags", { tags: Math.abs(brg) < 30 ? [{ id: 1, mm: r1(Math.hypot(3000 - pose.x, 1500 - pose.y), 0), brg_deg: r1(-brg, 2), q: 2 }, { id: 4, mm: 1800, brg_deg: r1(12 + noise(0.5), 2), q: 2 }] : [{ id: 4, mm: 1800, brg_deg: 12, q: 2 }] });
    }
  }

  /* 1 Hz */
  if (Math.round(t * 10) % 10 === 0) {
    if (ota >= 0) {
      ota += 10;
      pub("tele/ota", ota <= 100 ? { state: "downloading", to: "hub-v1.5.0", pct: ota, err: "", current: "hub-v1.4.0" }
        : { state: "idle", to: "", pct: 0, err: "", current: "hub-v1.5.0" }, true);
      if (ota > 100) ota = -1;
    }
    const v_ = 13.1 - (t % 600) / 600;
    pub("tele/power", { v: r1(v_ + noise(0.02), 3), a: r1(0.8 + Math.abs(v) / 400 + noise(0.05), 3), w: r1(v_ * 1.1, 2) });
    pub("tele/energy", { mode: v_ < 12.3 ? "save" : "normal", v_filt: r1(v_, 2), drive: true, water: true,
      sleep_s: 0, sleep_en: false, awake_s: Math.round(t) });
    pub("tele/soil", { raw: 2100, mv: 1690, pct: r1(42 + 5 * Math.sin(t / 30)) });
    pub("tele/water", { present: tank, pin: tank });
    pub("tele/water", { state: !auto.water_en ? "off" : tank ? "ok" : "no_water", fault: "none", median_pct: 41.5,
      day_ml: r1(dayMl), remaining_ml: r1(500 - dayMl) });
    pub("tele/mast", { on: mastOn });
    pub("tele/mission", { state: auto.mission_en ? "dwell" : "idle", fault: "none", shade: false, day: true, lux: 12000, lux_ref: 11000,
      contrast: 0.2, shade_s: 0, wait_s: 0, probe: 0 });
    pub("tele/pilot", { state: goto ? "drive" : pilotEnd, fail: "none",
      dist_mm: goto ? r1(Math.hypot(goto.x - pose.x, goto.y - pose.y), 0) : 0, err_deg: 0, v_l: vl, v_r: vr,
      x_mm: pose.x, y_mm: pose.y, th_deg: pose.th, area_src: "seek", detour: 0, avoids: 0 });
    pub("head/link", { up: mastOn, ok: Math.round(t * 20), sent: Math.round(t * 20), crc: 0, len: 0, ver: 5,
      retx: 0, timeouts: 0, overflow: 0 });
    if (mastOn) {
      pub("head/mag", { field_h_ut: r1(19.9 + noise(0.3), 2), dip_deg: -66.5, field_ut: 50.1, gyro_bias_dps: 0.012,
        hdg_sigma_deg: 2.4, mag_cal_ok: true, mag_disturbed: t % 200 > 180, mag_collecting: false, dist_cause: 0 });
      pub("head/sun", { az_deg: 180, el_deg: 20, lux: [900, 1200, 800, 1000], valid: true });
    }
    pub("tele/pump", { running: t < pumpUntil, remaining_ms: r1(Math.max(0, pumpUntil - t) * 1000, 0), doses: 3, total_ms: 36000, window_ms: 0,
      refused_interval: 0, refused_limit: 0, refused_dry: 0, last: "auto" });
    pub("tele/temp", { c: [24.5 + noise(0.1)], err: 0, rescan: 0 });
    pub("tele/nav_sun", { utc_ok: true, gate: 4, sun_vs_mag_deg: 12.5, seen: 40, gated: 12, att_age_ms: 30,
      gyro_ok: true, gyro_vs_odo_dps: 0.3 });
    pub("head/status", { uptime_s: Math.round(t), sensors_ok: 31, errors: 0 });
    pub("tele/sys", { uptime_s: Math.round(t), heap: 180000, rssi_dbm: -61 });
  }
  /* 0,1 Hz */
  if (Math.round(t * 10) % 100 === 0 && mastOn) {
    pub("head/weather", { t_c: r1(21.4 + noise(0.2), 2), rh_pct: r1(48 + noise(1), 2), p_hpa: r1(1013.2 + noise(0.3), 2) });
    pub("tele/log", { lvl: "W", t_ms: Math.round(t * 1000), tag: "fake", msg: "ostrzezenie testowe co 10 s" });
  }
}, DT * 1000);
