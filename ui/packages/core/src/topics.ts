/**
 * Payloady tematow MQTT robota. Zrodlo prawdy to firmware - przy kazdym
 * typie stoi plik, ktory go publikuje. Nowe pole w firmware = dopisac tutaj,
 * a kompilator pokaze kazde miejsce, ktore powinno je uwzglednic.
 *
 * Tematy sa wzgledne wobec prefiksu (np. "flora/robot1"): "tele/power".
 */

/** hub_telemetry.c */
export interface TeleSys { uptime_s: number; heap: number; rssi_dbm: number }

/** hub_telemetry.c, INA226 */
export interface TelePower { v: number; a: number; w: number }

/** hub_power.c */
export type EnergyMode = "normal" | "save" | "survival";
export interface TeleEnergy {
  mode: EnergyMode; v_filt: number | null; drive: boolean; water: boolean;
  sleep_s: number; sleep_en: boolean; awake_s: number;
}

/** hub_telemetry.c; stall = "none" | "left" | "right" (kolo stoi) | "current" (przeciazenie) */
export interface TeleDrive {
  pwr_l: number; pwr_r: number; cnt_l: number; cnt_r: number; mm_l: number; mm_r: number;
  v_l_mm_s: number; v_r_mm_s: number; stall: string;
}

/** hub_telemetry.c - tele/pose i warianty tele/pose_<nazwa> */
export interface TelePose {
  x_mm: number; y_mm: number; th_deg: number; b_deg: number;
  sx_mm: number; sy_mm: number; sth_deg: number; spos_mm: number;
  src: number; n_head: number; n_sun: number; n_tag: number; n_rej: number; n_rec: number;
}

/** hub_telemetry.c; pct null bez kalibracji soil_dry/soil_wet */
export interface TeleSoil { raw: number; mv: number; pct: number | null }

/**
 * Na tele/water publikuja DWA moduly: czujnik zbiornika (hub_telemetry.c:
 * present, pin) i podlewanie (hub_water.c: state, fault, ...). Store skleja
 * oba w jeden obiekt, wiec kazde pole jest opcjonalne.
 */
export type WaterState =
  | "ok" | "dry" | "dosing" | "soak" | "no_water" | "limit" | "no_sensor" | "fault" | "off" | "no_cal";
export interface TeleWater {
  present?: boolean; pin?: boolean;
  state?: WaterState | string; fault?: string; median_pct?: number | null;
  day_ml?: number; remaining_ml?: number;
}

/** hub_telemetry.c */
export interface TelePump {
  running: boolean; remaining_ms: number; doses: number; total_ms: number; window_ms: number;
  refused_interval: number; refused_limit: number; refused_dry: number; last: string;
}

/** hub_telemetry.c */
export interface TeleMast { on: boolean }

/** hub_telemetry.c, DS18B20; null = blad odczytu */
export interface TeleTemp { c: (number | null)[]; err: number; rescan: number }

/** hub_telemetry.c; null = brak echa */
export type SonarStatus = "ok" | "echo" | "range" | "err" | "busy" | "off";
export interface TeleSonar {
  mm_a: number | null; mm_b: number | null; mm_c: number | null;
  near_a: number | null; near_b: number | null; near_c: number | null;
  st_a: SonarStatus; st_b: SonarStatus; st_c: SonarStatus;
  sonar_sel: string; sound_m_s: number;
}

/** hub_pilot.c */
export type PilotState = "idle" | "turn" | "drive" | "final" | "done" | "failed";
export interface TelePilot {
  state: PilotState; fail: string; dist_mm: number; err_deg: number; v_l: number; v_r: number;
  x_mm: number; y_mm: number; th_deg: number; area_src: string; detour: number; avoids: number;
}

/** hub_mission.c */
export type MissionState =
  | "idle" | "dwell" | "seek_move" | "seek_measure" | "water" | "low_batt" | "hold" | "fault";
export interface TeleMission {
  state: MissionState; fault: string; shade: boolean; day: boolean;
  lux: number | null; lux_ref: number | null; contrast: number;
  shade_s: number; wait_s: number; probe: number;
}

/** hub_safety.c - straznik napedu */
export interface TeleSafety {
  en: boolean; fwd: boolean; rev: boolean; turn: boolean; auto: boolean;
  limit: number; reasons: number; front_mm: number | null; rear_mm: number | null;
}

/** hub_telemetry.c - lacze UART glowica-bryla */
export interface HeadLink {
  up: boolean; ok: number; sent: number; crc: number; len: number; ver: number;
  retx: number; timeouts: number; overflow: number;
}

/** hub_telemetry.c (z glowicy) */
export interface HeadAttitude {
  hdg_deg: number; sigma_deg: number; rate_dps: number; pitch_deg: number; roll_deg: number;
  q: number; flags: number; age_ms: number;
}

/** hub_telemetry.c (z glowicy) */
export interface HeadMag {
  field_h_ut: number; dip_deg: number; field_ut: number; gyro_bias_dps: number;
  hdg_sigma_deg: number; mag_cal_ok: boolean; mag_disturbed: boolean; mag_collecting: boolean;
  dist_cause: number;
}

/** hub_telemetry.c, BME280 */
export interface HeadWeather { t_c: number; rh_pct: number; p_hpa: number }

/**
 * hub_telemetry.c; cm: 16 sektorow od lewej do prawej.
 * 0 = nie wiem, 1..253 = cm, 254 = czysto (flora_msgs.h).
 */
export interface HeadObstacles { fov_deg: number; valid: boolean; cm: number[] }
export const OBSTACLE_UNKNOWN = 0;
export const OBSTACLE_CLEAR = 254;

/** hub_telemetry.c */
export interface SeenTag { id: number; mm: number; brg_deg: number; q: number }
export interface HeadTags { tags: SeenTag[] }

/** config_tags/<id> (retain); pusty payload = palik usuniety */
export interface ConfigTag { x_mm: number; y_mm: number }

/** config_seek (retain); area = [x0, y0, x1, y1] w mm */
export interface ConfigSeek { area?: [number, number, number, number] | null }

/** config_nav (retain) - tylko pola uzywane przez klienta */
export interface ConfigNav {
  cam_x_mm?: number; cam_y_mm?: number; cam_yaw_deg?: number; cam_h_mm?: number; tag_h_mm?: number;
  site_lat?: number; site_lon?: number;
  [k: string]: unknown;
}

/** hub_autocfg.c - przelaczniki automatyki, 0/1 (retain) */
export const AUTO_SWITCHES = ["guard_en", "pilot_en", "water_en", "mission_en", "sleep_en", "mdd_key_en"] as const;
export type AutoSwitch = (typeof AUTO_SWITCHES)[number];
export type ConfigAuto = Partial<Record<AutoSwitch, number>>;

/** hub_autocfg.c - progi podlewania (retain) */
export interface ConfigWater {
  w_dry?: number; w_wet?: number; w_dose_ml?: number; w_soak_s?: number; w_day_ml?: number;
}

/** hub_config.c - kalibracje (retain); pump_ml_s = 0 bez kalibracji pompki */
export interface ConfigCal { pump_ml_s?: number; ina_shunt?: number; ina_shunt_active?: number }

/** hub_config.c - parametry napedu (retain) */
export interface ConfigDrive {
  drive_mode?: "pwm" | "pid";
  pid_kp?: number; pid_ki?: number; pid_kd?: number; pid_kff?: number; pid_ks?: number;
  pid_acc?: number; pid_vmax?: number;
  [k: string]: unknown;
}

/** flora_ota.c - stan aktualizacji */
export interface OtaStatus { state?: string; pct?: number; to?: string; err?: string; current?: string; [k: string]: unknown }

/**
 * flora_net.c - siec, z ktora robot FAKTYCZNIE sie polaczyl (retain). Bryla na
 * "net", glowica na "headnet". Brak tematu = firmware sprzed tej funkcji.
 */
export interface NetReport {
  /** Losowy po kazdym starcie: po nim widac, ze raport jest nowy. */
  id: string;
  ssid: string;
  /** Siec zapisana w ustawieniach. */
  want: string;
  src: "nvs" | "prev" | "default" | "local";
  /** Czemu siec z ustawien nie zadzialala. */
  fail: "none" | "no_ap" | "auth" | "wifi" | "broker";
}

/** flora_net.c - wynik cmd/wifi_scan (bez retain); ok = robot polaczy sie z ta siecia */
export interface WifiAp { ssid: string; rssi: number; ok: boolean }
export interface WifiScan { aps?: WifiAp[]; err?: string }

/** tele/log i head/log */
export interface LogLine { lvl: "E" | "W" | "I" | "D" | "V"; t_ms: number; tag?: string; msg: string }

/** Temat -> typ payloadu. Tematy spoza mapy maja typ unknown. */
export interface TopicMap {
  "tele/sys": TeleSys;
  "tele/power": TelePower;
  "tele/energy": TeleEnergy;
  "tele/drive": TeleDrive;
  "tele/pose": TelePose;
  "tele/soil": TeleSoil;
  "tele/water": TeleWater;
  "tele/pump": TelePump;
  "tele/mast": TeleMast;
  "tele/temp": TeleTemp;
  "tele/sonar": TeleSonar;
  "tele/pilot": TelePilot;
  "tele/mission": TeleMission;
  "tele/safety": TeleSafety;
  "head/link": HeadLink;
  "head/attitude": HeadAttitude;
  "head/mag": HeadMag;
  "head/weather": HeadWeather;
  "head/obstacles": HeadObstacles;
  "head/tags": HeadTags;
  "config_seek": ConfigSeek;
  "config_nav": ConfigNav;
  "config_auto": ConfigAuto;
  "config_drive": ConfigDrive;
  "config_water": ConfigWater;
  "config_cal": ConfigCal;
  "tele/ota": OtaStatus;
  "head/ota": OtaStatus;
  "head/camota": OtaStatus;
  "net": NetReport;
  "headnet": NetReport;
  "wifi_scan": WifiScan;
}
export type KnownTopic = keyof TopicMap;

/** Ostatnie dane: znane tematy z typami, reszta jako unknown. */
export type TopicData = { [K in KnownTopic]?: TopicMap[K] } & Record<string, unknown>;
