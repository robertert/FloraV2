import { describe, expect, it } from "vitest";
import {
  applyAlign, backdropAlign, markOrder, orthoUrl, scaleRatio, DRIVE_MOVE_MS, DRIVE_REPEAT_MS, DriveControl, arrowWheels, driveText, guardAllows, stickWheels, MapModel, activityTile, alerts, applyMessage, compassPoint,
  createRobotStore, distText, fitView, ingest, initialState, isFresh, isSilent, obstacleTile,
  bleJoin, bleLogin, bleScan, labelProblem, parseLabel, gestureView, changeWifi, robotBase, robotName, headWifi, scanWifi, wifiProblem, gotoProblem, sectorKind, soilTile, command, failText, stopAll, stopPlan, toMap, toScreen, waterTile, zoomAt, LOG_MAX,
} from "../src";

describe("store", () => {
  it("skleja tele/water z dwoch nadawcow", () => {
    const s = createRobotStore();
    ingest(s, "tele/water", '{"present":true,"pin":true}', 1);
    ingest(s, "tele/water", '{"state":"dry","fault":"none","day_ml":120}', 2);
    expect(s.getState().data["tele/water"]).toEqual(
      { present: true, pin: true, state: "dry", fault: "none", day_ml: 120 });
    ingest(s, "tele/water", '{"present":false,"pin":false}', 3);
    expect(s.getState().data["tele/water"]?.state).toBe("dry");
    expect(s.getState().data["tele/water"]?.present).toBe(false);
  });

  it("status, ack i uszkodzony JSON", () => {
    const st = initialState();
    expect(applyMessage(st, "status", "offline", 0)).toEqual({ status: "offline" });
    expect(applyMessage(st, "ack/pump", "ok", 5)?.lastAck).toMatchObject({ cmd: "pump", ok: true, head: false });
    expect(applyMessage(st, "headack/ota", "busy", 5)?.lastAck).toMatchObject({ cmd: "ota", ok: false, head: true });
    expect(applyMessage(st, "tele/power", "{nie json", 0)).toBeNull();
  });

  it("pusty payload kasuje temat", () => {
    const s = createRobotStore();
    ingest(s, "config_tags/3", '{"x_mm":1,"y_mm":2}', 1);
    ingest(s, "config_tags/3", "", 2);
    expect("config_tags/3" in s.getState().data).toBe(false);
  });

  it("logi najnowsze na gorze, z limitem", () => {
    const s = createRobotStore();
    for (let i = 0; i < LOG_MAX + 5; i++) ingest(s, "tele/log", JSON.stringify({ lvl: "W", t_ms: i, msg: "m" + i }));
    ingest(s, "head/log", '{"lvl":"E","t_ms":1,"msg":"glowa"}');
    const logs = s.getState().logs;
    expect(logs).toHaveLength(LOG_MAX);
    expect(logs[0]).toMatchObject({ src: "glowica", line: { msg: "glowa" } });
  });
});

describe("freshness", () => {
  it("rozroznia cisze od braku tematu", () => {
    const seen = { "head/link": 0, "tele/power": 0 };
    expect(isFresh(seen, "head/link", 9_000)).toBe(true);
    expect(isSilent(seen, "head/link", 11_000)).toBe(true);     // limit 10 s
    expect(isSilent(seen, "tele/power", 11_000)).toBe(false);   // domyslnie 15 s
    expect(isSilent(seen, "tele/soil", 99_000)).toBe(false);    // nigdy nie przyszedl
  });
});

describe("kafelki", () => {
  it("utyk i offline wygrywaja z pilotem", () => {
    const d = {
      "tele/pilot": { state: "drive", fail: "none", dist_mm: 1200, detour: 0 },
      "tele/drive": { v_l_mm_s: 100, v_r_mm_s: 100, stall: "left" },
    } as never;
    expect(activityTile(d)).toMatchObject({ big: "utyk koła", level: "bad" });
    expect(activityTile(d, "offline")).toMatchObject({ big: "offline", level: "bad" });
    const ok = { "tele/pilot": { state: "drive", dist_mm: 1200, detour: 1 } } as never;
    expect(activityTile(ok).sub).toEqual(["zostało 1.2 m", "objeżdża przeszkodę"]);
  });

  it("nieznany stan misji pokazuje sie surowo", () => {
    expect(activityTile({ "tele/mission": { state: "nowy_stan", fault: "none" } } as never).big).toBe("nowy_stan");
  });

  it("gleba bez kalibracji", () => {
    expect(soilTile({ "tele/soil": { raw: 1, mv: 1500, pct: null } })).toMatchObject({ big: "-", pct: null });
    expect(soilTile({ "tele/soil": { raw: 1, mv: 1, pct: 140 } }).pct).toBe(100);
  });

  it("woda: zbiornik i podlewanie", () => {
    expect(waterTile({ "tele/water": { present: false, state: "dosing", day_ml: 50 } }))
      .toEqual({ big: "zbiornik pusty", level: "bad", sub: ["podlewanie: podlewa", "dziś 50 ml"] });
  });

  it("przeszkody: kamera blizej niz dalmierz, 0 i 254 to nie przeszkoda", () => {
    const cm = Array(16).fill(254);
    cm[3] = 0; cm[7] = 25;
    const t = obstacleTile({
      "tele/sonar": { near_a: 900, near_b: null, near_c: null, mm_a: 950, mm_b: null, mm_c: null },
      "head/obstacles": { fov_deg: 60, valid: true, cm },
    } as never);
    expect(t).toMatchObject({ big: "25 cm", level: "bad" });
    expect(t.sub[0]).toBe("najbliżej: kamera");
    expect(t.sectors[3]).toBe("unknown");
    expect(t.sectors[0]).toBe("clear");
    expect(sectorKind(25, false)).toBe("unknown");
  });

  it("przeszkody: czysto", () => {
    expect(obstacleTile({ "head/obstacles": { fov_deg: 60, valid: true, cm: [254, 254] } }).big).toBe("czysto");
  });

  it("etykiety", () => {
    expect(compassPoint(359)).toBe("N");
    expect(compassPoint(-90)).toBe("W");
    expect(distText(450)).toBe("45 cm");
  });
});

describe("uwagi", () => {
  it("pusto, gdy wszystko gra", () => {
    expect(alerts({ data: { "tele/mast": { on: true } }, connected: true, status: "online" })).toEqual([]);
  });
  it("najpierw krytyczne, potem ostrzezenia", () => {
    const a = alerts({
      data: { "tele/mast": { on: false }, "tele/drive": { stall: "right" } } as never,
      connected: true, silent: ["glowica"],
    });
    expect(a.map((x) => x.level)).toEqual(["bad", "warn", "warn"]);
    expect(a[2]!.text).toContain("glowica");
  });
  it("zimny akumulator: ostrzezenie ponizej 5 st, alarm od 0 st, brak odczytu milczy", () => {
    const at = (c: (number | null)[]) =>
      alerts({ data: { "tele/temp": { c, err: 0, rescan: 0 } }, connected: true }).map((a) => a.id + ":" + a.level);
    expect(at([5])).toEqual([]);
    expect(at([4.9])).toEqual(["cold:warn"]);
    expect(at([0])).toEqual(["cold:bad"]);
    expect(at([-3.2])).toEqual(["cold:bad"]);
    expect(at([20, 2])).toEqual(["cold:warn"]);
    expect(at([null])).toEqual([]);
    expect(at([])).toEqual([]);
  });
  it("brak brokera", () => {
    expect(alerts({ data: {}, connected: false })[0]!.text).toBe("brak połączenia z brokerem");
  });
});

describe("mapa", () => {
  it("toScreen i toMap sa odwrotne; x do gory, y w lewo", () => {
    const v = { cx: 1000, cy: -500, ppm: 0.2 };
    const [px, py] = toScreen(v, 800, 600, 1500, 0);
    expect(toMap(v, 800, 600, px, py).map((n) => Math.round(n))).toEqual([1500, 0]);
    const [ax, ay] = toScreen(v, 800, 600, 2000, -500);   // dalej w x = wyzej
    expect(ax).toBe(400);
    expect(ay).toBeLessThan(300);
    const [bx] = toScreen(v, 800, 600, 1000, 0);           // wieksze y = w lewo
    expect(bx).toBeLessThan(400);
  });

  it("zoom trzyma punkt pod kursorem", () => {
    const v = { cx: 0, cy: 0, ppm: 0.1 };
    const before = toMap(v, 800, 600, 100, 100);
    const nv = zoomAt(v, 800, 600, 100, 100, 2);
    const after = toMap(nv, 800, 600, 100, 100);
    expect(after[0]).toBeCloseTo(before[0]);
    expect(after[1]).toBeCloseTo(before[1]);
  });

  it("model: slad, paliki, cel", () => {
    const m = new MapModel();
    m.ingest("tele/pose", { x_mm: 0, y_mm: 0, th_deg: 0 });
    m.ingest("tele/pose", { x_mm: 2, y_mm: 0, th_deg: 0 });     // < 5 mm - nie do sladu
    m.ingest("tele/pose", { x_mm: 100, y_mm: 0, th_deg: 0 });
    expect(m.trail["tele/pose"]).toHaveLength(2);
    m.ingest("config_tags/7", { x_mm: 3000, y_mm: 1000 });
    m.ingest("config_seek", { area: [-1000, -1000, 4000, 2000] });
    const v = fitView(m, 800, 600);
    expect(v.cx).toBe(1500);
    m.setTarget({ x: 1, y: 1 });
    m.ingest("tele/pilot", { state: "done" });
    expect(m.target).toBeNull();
    m.ingest("config_tags/7", null);
    expect(m.tags["7"]).toBeUndefined();
  });

  it("promien do znacznika: 1 m na wprost przy kamerze w srodku", () => {
    const m = new MapModel();
    m.ingest("config_nav", { cam_x_mm: 0, cam_y_mm: 0, cam_yaw_deg: 0, cam_h_mm: 0, tag_h_mm: 0 });
    m.ingest("tele/pose", { x_mm: 0, y_mm: 0, th_deg: 0 });
    m.ingest("head/tags", { tags: [{ id: 1, mm: 1000, brg_deg: 0, q: 1 }] }, 1000);
    const [r] = m.seenRays(1500);
    expect(r!.to.x).toBeCloseTo(1000);
    expect(r!.to.y).toBeCloseTo(0);
    expect(m.seenRays(5000)).toEqual([]);
  });
});

describe("dead-man jazdy", () => {
  function fake() {
    const sent: string[] = [];
    let fn: (() => void) | null = null;
    const d = new DriveControl((c, p) => sent.push(c + ":" + p), {
      setInterval: (f, ms) => { expect(ms).toBe(DRIVE_REPEAT_MS); fn = f; return 1; },
      clearInterval: () => { fn = null; },
    });
    return { d, sent, tick: () => fn?.() };
  }
  it("powtarza kierunek, ten sam drugi raz = stop", () => {
    const { d, sent, tick } = fake();
    d.set("fwd");
    tick(); tick();
    expect(sent).toEqual(["drive:fwd", "drive:fwd", "drive:fwd"]);
    d.set("fwd");
    tick();
    expect(sent.at(-1)).toBe("drive:stop");
    expect(d.dir).toBeNull();
  });
  it("zmiana kierunku zatrzymuje stare powtarzanie", () => {
    const { d, sent, tick } = fake();
    d.set("left");
    d.set("right");
    tick();
    expect(sent).toEqual(["drive:left", "drive:right", "drive:right"]);
  });
});

describe("joystick i dwie strzalki", () => {
  it("miesza kola", () => {
    expect(arrowWheels(["fwd"])).toEqual([100, 100]);
    expect(arrowWheels(["right"])).toEqual([100, -100]);
    expect(arrowWheels(["fwd", "right"])).toEqual([100, 33]);
    expect(arrowWheels(["back", "right"])).toEqual([-100, -33]);
    expect(arrowWheels(["fwd", "back"])).toEqual([0, 0]);
    expect(arrowWheels(["fwd", "back", "left"])).toEqual([-100, 100]);
  });
  it("joystick: strefa martwa, osie, ciaglosc i brak pelzania kola", () => {
    expect(stickWheels(0.1, 0.1, false).wheels).toEqual([0, 0]);
    expect(stickWheels(0.1, 1, false).wheels).toEqual([100, 100]);
    expect(stickWheels(1, 0.1, false)).toEqual({ wheels: [100, -100], spinning: true });
    /* 24 stopnie od poziomu: luk, ale trwajacy obrot sie utrzymuje */
    const [x, y] = [Math.cos(0.42), Math.sin(0.42)];
    expect(stickWheels(x, y, false).spinning).toBe(false);
    expect(stickWheels(x, y, true).spinning).toBe(true);
    for (let a = 0; a < 360; a++) for (const d of [0.2, 0.5, 1]) {
      const { wheels, spinning } = stickWheels(d * Math.sin(a * Math.PI / 180), d * Math.cos(a * Math.PI / 180), false);
      for (const p of wheels) { expect(Math.abs(p) === 0 || Math.abs(p) >= 20).toBe(true); expect(Math.abs(p)).toBeLessThanOrEqual(100); }
      if (!spinning && a > 90 && a < 270) expect(Math.max(...wheels)).toBeLessThanOrEqual(0);
    }
  });
  it("straznik jak w firmware: luk to jazda", () => {
    const sf = { en: true, fwd: false, rev: true, turn: true } as never;
    expect(guardAllows(sf, [100, 33])).toBe(false);
    expect(guardAllows(sf, [100, -100])).toBe(true);
    expect(guardAllows(sf, [-100, -33])).toBe(true);
    expect(guardAllows(undefined, [100, 100])).toBe(true);
  });
  it("move: od razu, potem najwyzej co 100 ms, powtorka co 300 ms, zera = stop", () => {
    const sent: string[] = [];
    let fn: (() => void) | null = null;
    const d = new DriveControl((_c, p) => sent.push(p), {
      setInterval: (f, ms) => { expect(ms).toBe(DRIVE_MOVE_MS); fn = f; return 1; }, clearInterval: () => { fn = null; },
    });
    d.move([50, 50]); d.move([60, 50]); d.move([70, 50]);
    expect(sent).toEqual(["50 50"]);
    fn!(); fn!(); fn!();
    expect(sent).toEqual(["50 50", "70 50"]);
    fn!();
    expect(sent).toEqual(["50 50", "70 50", "70 50"]);
    d.move([100, 100]); fn!();
    expect(sent.at(-1)).toBe("fwd");
    d.move([0, 0]);
    expect(sent.at(-1)).toBe("stop");
    expect(fn).toBeNull();
    expect(d.active).toBe(false);
    d.move([0, 0]);
    expect(sent.filter((x) => x === "stop")).toHaveLength(1);
  });
  it("opis dla czlowieka", () => {
    expect(driveText([100, 33])).toBe("Jedzie do przodu i w prawo");
    expect(driveText([-33, -100])).toBe("Jedzie do tyłu i w lewo");
    expect(driveText([-100, 100])).toBe("Obraca się w lewo");
    expect(driveText(null)).toBe("");
  });
});

describe("zdjecie pod mapa", () => {
  const tags = { "1": { x: 0, y: 0 }, "2": { x: 0, y: 4000 }, "3": { x: 1000, y: 1000 } };
  it("dwa punkty: obrot, przesuniecie i skala", () => {
    /* zdjecie obrocone o 90 st., dwa razy mniejsze, przesuniete */
    const marks = { "1": { x: 500, y: 100 }, "2": { x: 2500, y: 100 } };
    const a = backdropAlign({ kind: "photo", marks }, tags)!;
    expect(applyAlign(a, marks["2"]).x).toBeCloseTo(0);
    expect(applyAlign(a, marks["2"]).y).toBeCloseTo(4000);
    const q = applyAlign(a, { x: 500, y: -900 });   /* w prawo na zdjeciu = w gore mapy */
    expect([Math.round(q.x), Math.round(q.y)]).toEqual([2000, 0]);
    expect(scaleRatio(marks, tags)).toBeCloseTo(2);
  });
  it("ortofoto trzyma skale 1, blad dzieli po rowno", () => {
    const a = backdropAlign({ kind: "ortho", marks: { "1": { x: 0, y: 0 }, "2": { x: 0, y: 5000 } } }, tags)!;
    expect(Math.hypot(a.c, a.s)).toBeCloseTo(1);
    expect(applyAlign(a, { x: 0, y: 0 }).y).toBeCloseTo(-500);
  });
  it("za malo palikow albo palik skasowany = brak tla", () => {
    expect(backdropAlign({ kind: "ortho", marks: { "1": { x: 0, y: 0 }, "9": { x: 0, y: 5000 } } }, tags)).toBeNull();
    expect(backdropAlign({ kind: "photo", marks: { "1": { x: 5, y: 5 }, "2": { x: 5, y: 5 } } }, tags)).toBeNull();
    expect(markOrder(tags)).toEqual(["1", "2", "3"]);
    expect(markOrder({ ...tags, "2": { x: 0, y: 10 }, "7": { x: 9000, y: 0 } }).slice(0, 2)).toEqual(["2", "7"]);
  });
  it("Geoportal: polnoc u gory, wschod z prawej, metry w terenie", () => {
    const u = new URL(orthoUrl({ lat: 52.213, lon: 21 }, [0, 0, 100_000, 50_000], 1000));
    const [w, s, e, n] = u.searchParams.get("BBOX")!.split(",").map(Number) as [number, number, number, number];
    expect(e).toBeCloseTo(2337709.306, 0);          /* y0 = 0: krawedz na poludniku kotwicy */
    expect((n - s) * Math.cos(52.213 * Math.PI / 180)).toBeCloseTo(100, 1);
    expect((e - w) * 2).toBeCloseTo(n - s, 1);
    expect([u.searchParams.get("WIDTH"), u.searchParams.get("HEIGHT")]).toEqual(["500", "1000"]);
  });
});

describe("serie", () => {
  it("zbiera tylko liczby, z limitem dlugosci", async () => {
    const { SeriesStore, SERIES_LEN } = await import("../src");
    const s = new SeriesStore();
    for (let i = 0; i < SERIES_LEN + 10; i++) s.ingest("tele/power", { v: i, a: null, txt: "x" }, i);
    expect(s.get("tele/power:v")!.v).toHaveLength(SERIES_LEN);
    expect(s.get("tele/power:v")!.v.at(-1)).toBe(SERIES_LEN + 9);
    expect(s.get("tele/power:a")).toBeUndefined();
    s.clear("tele/power");
    expect(s.get("tele/power:v")).toBeUndefined();
  });
});

/** Polaczenie na niby: zapisuje komendy, reply decyduje o ack. */
function fakeConn(reply: (cmd: string) => string | null, connected = true) {
  const subs = new Set<(rel: string, text: string) => void>();
  const sent: string[] = [];
  return {
    sent, connected,
    send(cmd: string, p: string | number = "") {
      sent.push(cmd + " " + p);
      const r = reply(cmd);
      if (r !== null) queueMicrotask(() => { for (const s of [...subs]) s("ack/" + cmd, r); });
    },
    onRaw(cb: (rel: string, text: string) => void) { subs.add(cb); return () => subs.delete(cb); },
    get listeners() { return subs.size; },
  };
}

describe("komendy z potwierdzeniem", () => {
  it("ok, odmowa, brak odpowiedzi, offline", async () => {
    const c = fakeConn((cmd) => (cmd === "pump" ? "ok" : cmd === "mission" ? "ESP_ERR_NOT_ALLOWED" : null));
    expect(await command(c, "pump", "off")).toEqual({ ok: true });
    const refused = await command(c, "mission", "seek");
    expect(refused).toEqual({ ok: false, why: "refused", code: "ESP_ERR_NOT_ALLOWED" });
    expect(failText(refused)).toContain("wyłączona");
    expect(await command(c, "mast", "on", 20)).toEqual({ ok: false, why: "timeout" });
    expect(c.listeners).toBe(0);
    const off = fakeConn(() => "ok", false);
    expect(await command(off, "pump", "off")).toEqual({ ok: false, why: "offline" });
    expect(off.sent).toEqual([]);
  });
});

describe("STOP", () => {
  const drive = (log: string[]) => ({ stop: () => { log.push("drive stop"); } });

  it("wylacza tylko to, co dziala, i naped zawsze pierwszy", async () => {
    const c = fakeConn(() => "ok");
    const r = await stopAll(c, drive(c.sent), {
      "config_auto": { mission_en: 1, water_en: 1 }, "tele/water": { state: "dosing" },
    });
    expect(c.sent).toEqual(["drive stop", "mission stop", "config/water_en 0", "pump off"]);
    expect(r).toEqual({ delivered: true, disabled: ["mission_en", "water_en"], failed: [] });
  });

  it("nie rusza podlewania, ktore nie dawkuje, ani wylaczonej misji", () => {
    expect(stopPlan({ "config_auto": { mission_en: 0, water_en: 1 }, "tele/water": { state: "ok" } }).map((p) => p.cmd))
      .toEqual(["pump"]);
  });

  it("nieznany stan misji = tez ja zatrzymuje", () => {
    expect(stopPlan({}).map((p) => p.cmd)).toEqual(["mission", "pump"]);
  });

  it("brak odpowiedzi to nie dostarczenie, odmowa pompki tak", async () => {
    const dead = fakeConn(() => null, false);
    expect((await stopAll(dead, drive([]), {})).delivered).toBe(false);
    const refuse = fakeConn(() => "ESP_ERR_INVALID_STATE");
    expect(await stopAll(refuse, drive([]), { "config_auto": { mission_en: 0 } }))
      .toEqual({ delivered: true, disabled: [], failed: ["pump"] });
  });
});

describe("mapa w telefonie", () => {
  const v = { cx: 1000, cy: -500, ppm: 0.1 };

  it("palec przesuwa, dwa palce skaluja wokol swojego srodka", () => {
    const p = gestureView(v, 400, 600, [[100, 100]], [[130, 80]]);
    expect(p.ppm).toBe(v.ppm);
    expect(toMap(p, 400, 600, 130, 80)).toEqual(toMap(v, 400, 600, 100, 100));
    const z = gestureView(v, 400, 600, [[100, 300], [200, 300]], [[50, 310], [250, 310]]);
    expect(z.ppm).toBeCloseTo(0.2);
    const a = toMap(z, 400, 600, 150, 310), b = toMap(v, 400, 600, 150, 300);
    expect(a[0]).toBeCloseTo(b[0]); expect(a[1]).toBeCloseTo(b[1]);
  });

  it("reset czysci poprzedniego robota", () => {
    const m = new MapModel();
    m.ingest("config_tags/1", { x_mm: 1, y_mm: 2 });
    m.ingest("tele/pose", { x_mm: 5, y_mm: 5, th_deg: 0 });
    const ver = m.version;
    m.reset();
    expect(m.tags).toEqual({}); expect(m.pose).toEqual({}); expect(m.trail["tele/pose"]).toEqual([]);
    expect(m.version).toBeGreaterThan(ver);
  });

  it("jazda do punktu: powod odmowy zanim zapyta robota", () => {
    const ok = {
      "tele/pose": { x_mm: 0, y_mm: 0 }, "config_auto": { pilot_en: 1 }, "config_drive": { drive_mode: "pid" },
      "tele/drive": { stall: "none" }, "config_seek": { area: [-1000, -1000, 3000, 1000] },
    } as never as Parameters<typeof gotoProblem>[0];
    expect(gotoProblem(ok, { x: 2500, y: 500 })).toBeNull();
    expect(gotoProblem(ok, { x: 2501, y: 0 })).toContain("granicy");          // margines 500 mm
    expect(gotoProblem({ ...ok, "config_seek": { area: null } }, { x: 9000, y: 0 })).toBeNull();
    expect(gotoProblem({ ...ok, "config_seek": { area: [0, 0, 700, 700] } }, { x: 350, y: 350 })).toContain("granicy");
    expect(gotoProblem({ ...ok, "config_auto": { pilot_en: 0 } }, { x: 0, y: 0 })).toContain("Ustawieniach");
    expect(gotoProblem({ ...ok, "config_drive": { drive_mode: "pwm" } }, { x: 0, y: 0 })).toContain("PID");
    expect(gotoProblem({}, { x: 0, y: 0 })).toContain("pozycji");
  });
});

describe("zmiana WiFi", () => {
  const rep = (id: string, src = "nvs", fail = "none") => JSON.stringify({ id, ssid: "dom", want: "nowa", src, fail });
  /** Robot, ktory potwierdza komendy i po restarcie bryly wysyla raporty. */
  function rig(o: { head?: boolean; refuse?: string; hub?: string; headRep?: string } = {}) {
    const store = createRobotStore();
    const sent: string[] = [];
    const cbs = new Set<(rel: string, text: string) => void>();
    const say = (rel: string, text: string) => { ingest(store, rel, text); for (const cb of [...cbs]) cb(rel, text); };
    const on = (head: boolean) => (cmd: string, p: string | number = "") => {
      const full = (head ? "head:" : "") + cmd;
      sent.push(full + "=" + p);
      setTimeout(() => {
        say((head ? "headack/" : "ack/") + cmd, full === o.refuse ? "ESP_ERR_INVALID_ARG" : "ok");
        if (full === "reboot") { if (o.hub) say("net", o.hub); if (o.headRep) say("headnet", o.headRep); }
      }, 0);
    };
    say("net", rep("a"));
    if (o.head) { say("headstatus", "online"); say("headnet", rep("b")); }
    const conn = { connected: true, send: on(false), sendHead: on(true), onRaw: (cb: (r: string, t: string) => void) => { cbs.add(cb); return () => cbs.delete(cb); } };
    return { store, sent, conn };
  }

  it("zapisuje obie jednostki, dopiero potem restartuje", async () => {
    const { store, sent, conn } = rig({ head: true, hub: rep("c"), headRep: rep("d") });
    const phases: string[] = [];
    const r = await changeWifi(conn, store, "nowa", "haslo123", (p) => phases.push(p), 50, 50);
    expect(r).toMatchObject({ ok: true, hub: { id: "c" }, head: { id: "d" } });
    expect(sent).toEqual(["head:config/wifi_ssid=nowa", "head:config/wifi_pass=haslo123",
      "config/wifi_ssid=nowa", "config/wifi_pass=haslo123", "head:reboot=1", "reboot=1"]);
    expect(phases).toEqual(["save", "reboot", "wait"]);
  });
  it("odmowa zapisu = bez restartu", async () => {
    const { store, sent, conn } = rig({ head: true, refuse: "config/wifi_pass" });
    expect(await changeWifi(conn, store, "nowa", "haslo123", undefined, 50, 50))
      .toMatchObject({ ok: false, why: "command", unit: "hub", saved: true });
    expect(sent.some((x) => x.includes("reboot"))).toBe(false);
  });
  it("powrot do starej sieci to nie sukces, a stary raport nie jest nowym", async () => {
    const back = rig({ hub: rep("c", "prev", "auth") });
    expect(await changeWifi(back.conn, back.store, "nowa", "zlehaslo", undefined, 50, 50)).toMatchObject({ ok: false, why: "fallback" });
    const same = rig({ hub: rep("a") });
    expect(await changeWifi(same.conn, same.store, "nowa", "haslo123", undefined, 30, 50)).toEqual({ ok: false, why: "missing" });
  });
  it("glowica: brak, stary firmware, nie wrocila", async () => {
    expect(headWifi({ data: {} })).toBe("offline");
    expect(headWifi({ headStatus: "online", data: {} })).toBe("old");
    const { store, conn } = rig({ head: true, hub: rep("c") });
    expect(await changeWifi(conn, store, "nowa", "haslo123", undefined, 30, 50)).toMatchObject({ ok: true, head: "missing" });
  });
  it("sprawdza dane przed wyslaniem", () => {
    expect(wifiProblem("Dom 2.4", "haslo123")).toBeNull();
    expect(wifiProblem("ą".repeat(16), "haslo123")).toBeNull();
    for (const [s, p] of [["", "haslo123"], ["ą".repeat(17), "haslo123"], ["dom ", "haslo123"], ["-", "haslo123"], ["dom", "krotkie"], ["dom", "x".repeat(64)], ["dom", "haslo123 "]] as const)
      expect(wifiProblem(s, p)).not.toBeNull();
  });
  it("skan: kolejnosc, odrzucone nazwy, stary firmware, brak wyniku", async () => {
    const conn = (ack: string, scan?: unknown) => {
      const cbs = new Set<(r: string, t: string) => void>();
      const say = (r: string, t: string) => { for (const cb of [...cbs]) cb(r, t); };
      return { connected: true, sendHead: () => {},
        send: () => { setTimeout(() => { say("ack/wifi_scan", ack); if (scan) say("wifi_scan", JSON.stringify(scan)); }, 0); },
        onRaw: (cb: (r: string, t: string) => void) => { cbs.add(cb); return () => cbs.delete(cb); } };
    };
    const ap = (ssid: string, rssi: number, ok = true) => ({ ssid, rssi, ok });
    const r = await scanWifi(conn("ok", { aps: [ap("hotel", -40, false), ap("b", -70), ap("a", -50), ap("x ", -30), ap("z\uFFFD", -30)] }), 50, 50);
    expect(r.ok && r.aps.map((a) => a.ssid)).toEqual(["a", "b", "hotel"]);
    expect(await scanWifi(conn("ESP_ERR_NOT_SUPPORTED"), 50, 50)).toEqual({ ok: false, why: "old" });
    expect(await scanWifi(conn("ok", { err: "ESP_FAIL" }), 50, 50)).toEqual({ ok: false, why: "failed" });
    expect(await scanWifi(conn("ok"), 20, 50)).toEqual({ ok: false, why: "failed" });
  });
});

it("numer robota <-> prefiks tematow", () => {
  expect(["fl-k7m3xq", " FL-K7M3XQ ", "flora/robot1/", "sim/robot1"].map(robotBase))
    .toEqual(["flora/fl-k7m3xq", "flora/fl-k7m3xq", "flora/robot1", "sim/robot1"]);
  expect(["flora/fl-k7m3xq", "sim/robot1"].map(robotName)).toEqual(["fl-k7m3xq", "sim/robot1"]);
});

describe("Bluetooth", () => {
  /** Robot, ktory na kolejne pytania do punktu daje kolejne odpowiedzi (ostatnia w kolko). */
  const link = (replies: Record<string, (string | Error)[]>) => {
    const asked: string[] = [];
    return { asked, ask: async (path: string, text: string) => {
      asked.push(path + " " + text);
      const q = replies[path];
      const r = q && (q.length > 1 ? q.shift() : q[0]);
      if (r === undefined || r instanceof Error) throw r ?? new Error("brak punktu");
      return r;
    } };
  };
  const info = (join: string, server = false, fail = "none") =>
    JSON.stringify({ serial: "fl-k7m3xq", fw: "x", ssid: "dom", wifi: join === "ok", server, join, fail });

  it("naklejka", () => {
    expect(parseLabel("flora://dodaj?s=FL-k7m3xq&k=abcd2345")).toEqual({ serial: "fl-k7m3xq", code: "abcd2345" });
    expect(parseLabel("flora:///dodaj?k=a%26cd2345&s=robot1")).toEqual({ serial: "robot1", code: "a&cd2345" });
    for (const t of ["https://x.pl/?s=robot1&k=abcd2345", "flora://dodaj?s=robot1", "flora://dodaj?s=a/b&k=abcd2345", "flora://dodaj?s=%&k=abcd2345"])
      expect(parseLabel(t)).toBeNull();
    expect(labelProblem({ serial: "robot1", code: "krotki" })).toMatch(/Kod/);
  });

  it("skan w porcjach", async () => {
    const l = link({ "flora-scan": ['{"state":"busy","next":-1,"aps":[]}', '{"state":"busy","next":-1,"aps":[]}',
      '{"state":"ok","next":1,"aps":[{"ssid":"b","rssi":-70,"ok":true}]}', '{"state":"ok","next":-1,"aps":[{"ssid":"a","rssi":-50,"ok":true}]}'] });
    expect(await bleScan(l, 0)).toEqual({ ok: true, aps: [{ ssid: "a", rssi: -50, ok: true }, { ssid: "b", rssi: -70, ok: true }] });
    expect(l.asked).toEqual(["flora-scan start", "flora-scan 0", "flora-scan 0", "flora-scan 1"]);
    expect(await bleScan(link({ "flora-scan": ['{"state":"err","next":-1,"aps":[]}'] }), 0)).toEqual({ ok: false, why: "failed" });
  });

  it("zmiana sieci", async () => {
    const phases: string[] = [];
    const ok = link({ "flora-wifi": ['{"ok":true}'], "flora-info": [info("busy"), new Error("zaklocenia"), info("ok"), info("ok", true)] });
    expect(await bleJoin(ok, "dom", "tajne123", (p) => phases.push(p), 0)).toMatchObject({ ok: true });
    expect(ok.asked[0]).toBe("flora-wifi dom\ntajne123");
    expect(phases).toEqual(["wifi", "server"]);
    const wifi = ['{"ok":true}'];
    expect(await bleJoin(link({ "flora-wifi": wifi, "flora-info": [info("failed", true, "auth")] }), "dom", "x", undefined, 0))
      .toMatchObject({ why: "wifi", info: { fail: "auth" } });
    expect(await bleJoin(link({ "flora-wifi": wifi, "flora-info": [info("ok")] }), "dom", "x", undefined, 0, 3, 3)).toMatchObject({ why: "server" });
    expect(await bleJoin(link({ "flora-wifi": wifi, "flora-info": [info("busy")] }), "dom", "x", undefined, 0, 3, 3)).toEqual({ ok: false, why: "timeout" });
    expect(await bleJoin(link({ "flora-wifi": ['{"err":"busy"}'] }), "dom", "x", undefined, 0)).toEqual({ ok: false, why: "busy" });
    await expect(bleJoin(link({ "flora-wifi": wifi, "flora-info": [new Error("zerwane")] }), "dom", "x", undefined, 0)).rejects.toThrow("zerwane");
  });

  it("login do serwera", async () => {
    expect(await bleLogin(link({ "flora-login": ["robot1\nhaslo"] }))).toEqual({ user: "robot1", pass: "haslo" });
    expect(await bleLogin(link({ "flora-login": ["robot1\n"] }))).toBeNull();
    expect(await bleLogin(link({}))).toBeNull();
  });
});
