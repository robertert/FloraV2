/**
 * Mapa z gory na canvasie. Model (paliki, slady, poza) zyje w rdzeniu
 * (flora.map), tu tylko rysowanie i obsluga myszy/dotyku. Rysuje w petli
 * requestAnimationFrame, ale tylko gdy cos sie zmienilo.
 */
import {
  POSE_VARIANTS, fitView, gridStep, homeView, toMap, toScreen, zoomAt,
  type MapModel, type View,
} from "@flora/core";
import { useEffect, useRef, useState, type PointerEvent } from "react";
import { flora, load, save } from "../flora";

interface Colors { text: string; muted: string; bg: string; ok: string; warn: string }

function draw(g: CanvasRenderingContext2D, w: number, h: number, dpr: number,
              m: MapModel, v: View, on: Record<string, boolean>, col: Colors, now: number) {
  const S = (x: number, y: number) => toScreen(v, w, h, x, y);
  g.clearRect(0, 0, w, h);

  /* siatka: co 0,5 m, co drugi mocniej; przy malym zoomie rzadziej */
  const step = gridStep(v.ppm, 18 * dpr);
  const [xa, ya] = toMap(v, w, h, 0, h), [xb, yb] = toMap(v, w, h, w, 0);
  g.lineWidth = 1;
  for (let x = Math.floor(xa / step) * step; x <= xb; x += step) {
    const [, sy] = S(x, 0);
    g.strokeStyle = x === 0 ? col.muted : x % (2 * step) === 0 ? "#2f3742" : "#232a32";
    g.beginPath(); g.moveTo(0, sy); g.lineTo(w, sy); g.stroke();
  }
  for (let y = Math.floor(yb / step) * step; y <= ya; y += step) {
    const [sx] = S(0, y);
    g.strokeStyle = y === 0 ? col.muted : y % (2 * step) === 0 ? "#2f3742" : "#232a32";
    g.beginPath(); g.moveTo(sx, 0); g.lineTo(sx, h); g.stroke();
  }
  g.fillStyle = col.muted;
  g.font = 11 * dpr + "px ui-monospace, monospace";
  for (let x = Math.floor(xa / step) * step; x <= xb; x += 2 * step) {
    const [, sy] = S(x, 0);
    g.fillText((x / 1000).toFixed(step < 1000 ? 1 : 0) + " m", 4 * dpr, sy - 3 * dpr);
  }

  /* obszar pracy */
  if (m.area) {
    const [ax0, ay0, ax1, ay1] = m.area;
    const [p1x, p1y] = S(ax1, ay1), [p2x, p2y] = S(ax0, ay0);
    g.strokeStyle = col.warn; g.setLineDash([6 * dpr, 4 * dpr]); g.lineWidth = 1.5 * dpr;
    g.strokeRect(p1x, p1y, p2x - p1x, p2y - p1y); g.setLineDash([]);
  }

  /* paliki */
  for (const [id, t] of Object.entries(m.tags)) {
    const [sx, sy] = S(t.x, t.y), r = 6 * dpr;
    g.fillStyle = col.text; g.fillRect(sx - r, sy - r, 2 * r, 2 * r);
    g.fillStyle = col.bg; g.fillRect(sx - r / 2, sy - r / 2, r, r);
    g.fillStyle = col.text; g.fillText("tag " + id, sx + r + 3 * dpr, sy + 4 * dpr);
  }

  /* slady */
  for (const vr of POSE_VARIANTS) {
    const tr = m.trail[vr.topic];
    if (!on[vr.topic] || !tr || tr.length < 2) continue;
    g.strokeStyle = vr.color; g.globalAlpha = 0.7; g.lineWidth = 1.5 * dpr;
    g.beginPath();
    tr.forEach((p, i) => { const [sx, sy] = S(p.x, p.y); if (i) g.lineTo(sx, sy); else g.moveTo(sx, sy); });
    g.stroke(); g.globalAlpha = 1;
  }

  /* cel pilota */
  if (m.target) {
    const [sx, sy] = S(m.target.x, m.target.y), r = 8 * dpr;
    g.strokeStyle = col.ok; g.lineWidth = 2 * dpr;
    g.beginPath(); g.moveTo(sx - r, sy); g.lineTo(sx + r, sy); g.moveTo(sx, sy - r); g.lineTo(sx, sy + r); g.stroke();
    g.beginPath(); g.arc(sx, sy, r, 0, 2 * Math.PI); g.stroke();
  }

  /* roboty (warianty), glowny na wierzchu */
  for (const vr of [...POSE_VARIANTS].reverse()) {
    const p = m.pose[vr.topic];
    if (!on[vr.topic] || !p) continue;
    const [sx, sy] = S(p.x_mm, p.y_mm);
    const th = (p.th_deg || 0) * Math.PI / 180;
    if (vr.topic === "tele/pose" && p.spos_mm) {   /* niepewnosc pozycji */
      g.fillStyle = vr.color; g.globalAlpha = 0.12;
      g.beginPath(); g.arc(sx, sy, Math.max(2 * dpr, p.spos_mm * v.ppm), 0, 2 * Math.PI); g.fill();
      g.globalAlpha = 1;
    }
    /* trojkat: nos w kierunku th; ekran: x mapy do gory, y w lewo */
    const L = Math.max(10 * dpr, 300 * v.ppm), W = L * 0.55;
    const fx = -Math.sin(th), fy = -Math.cos(th), lx = -Math.cos(th), ly = Math.sin(th);
    g.fillStyle = vr.color; g.strokeStyle = col.bg; g.lineWidth = dpr;
    g.beginPath();
    g.moveTo(sx + fx * L * 0.6, sy + fy * L * 0.6);
    g.lineTo(sx - fx * L * 0.4 + lx * W / 2, sy - fy * L * 0.4 + ly * W / 2);
    g.lineTo(sx - fx * L * 0.4 - lx * W / 2, sy - fy * L * 0.4 - ly * W / 2);
    g.closePath(); g.fill(); g.stroke();
  }

  /* widziane teraz znaczniki */
  g.strokeStyle = col.ok; g.setLineDash([4 * dpr, 4 * dpr]); g.lineWidth = dpr;
  for (const r of m.seenRays(now)) {
    const [s1x, s1y] = S(r.from.x, r.from.y), [s2x, s2y] = S(r.to.x, r.to.y);
    g.beginPath(); g.moveTo(s1x, s1y); g.lineTo(s2x, s2y); g.stroke();
  }
  g.setLineDash([]);
}

function initialOn(): Record<string, boolean> {
  return Object.fromEntries(POSE_VARIANTS.map((v) => [v.topic, load("flora.map." + v.topic, String(v.on)) === "true"]));
}

/** advanced: pelny pasek (warianty EKF, skan, czyszczenie) jak w widoku szczegolowym. */
export function RobotMap({ advanced = false }: { advanced?: boolean }) {
  const cv = useRef<HTMLCanvasElement>(null);
  const view = useRef<View | null>(null);
  const dirty = useRef(true);
  const drag = useRef<{ px: number; py: number; cx: number; cy: number } | null>(null);
  const [follow, setFollow] = useState(false);
  const [gotoMode, setGotoMode] = useState(false);
  const [on, setOn] = useState(initialOn);
  const [info, setInfo] = useState("czekam na tele/pose");
  const followRef = useRef(follow);
  followRef.current = follow;
  const onRef = useRef(on);
  onRef.current = on;

  /* Rozmiar plotna = rozmiar elementu x gestosc pikseli. */
  useEffect(() => {
    const c = cv.current!;
    const ro = new ResizeObserver(() => {
      const r = c.getBoundingClientRect(), dpr = devicePixelRatio || 1;
      c.width = Math.max(1, Math.round(r.width * dpr));
      c.height = Math.max(1, Math.round(r.height * dpr));
      if (!view.current && c.width > 10 && c.height > 10) view.current = homeView(c.width, c.height);
      dirty.current = true;
    });
    ro.observe(c);
    return () => ro.disconnect();
  }, []);

  /* Petla rysowania. */
  useEffect(() => {
    let raf = 0, seenVersion = -1, lastInfo = "", lastRays = 0;
    const loop = () => {
      raf = requestAnimationFrame(loop);
      const c = cv.current, v = view.current, m = flora.map;
      if (!c || !v) return;
      const now = Date.now();
      const p = m.pose["tele/pose"];
      if (m.version !== seenVersion) {
        seenVersion = m.version;
        dirty.current = true;
        if (followRef.current && p) { v.cx = p.x_mm; v.cy = p.y_mm; }
      }
      /* promienie znacznikow gasna same po czasie - trzeba odswiezyc */
      const rays = m.seenRays(now).length;
      if (rays !== lastRays) { lastRays = rays; dirty.current = true; }
      if (!dirty.current) return;
      dirty.current = false;
      const css = getComputedStyle(document.documentElement);
      const col = (n: string) => css.getPropertyValue(n).trim();
      draw(c.getContext("2d")!, c.width, c.height, devicePixelRatio || 1, m, v, onRef.current,
           { text: col("--text"), muted: col("--muted"), bg: col("--bg"), ok: col("--ok"), warn: col("--warn") }, now);
      const txt = p
        ? "(" + p.x_mm.toFixed(0) + ", " + p.y_mm.toFixed(0) + ") mm, kurs " + (p.th_deg || 0).toFixed(1) +
          "°, ±" + (p.spos_mm || 0).toFixed(0) + " mm, znaczniki " + (p.n_tag || 0) + " / odrzucone " + (p.n_rej || 0)
        : "czekam na tele/pose";
      if (txt !== lastInfo) { lastInfo = txt; setInfo(txt); }
    };
    raf = requestAnimationFrame(loop);
    return () => cancelAnimationFrame(raf);
  }, []);

  useEffect(() => { dirty.current = true; }, [on, follow]);

  useEffect(() => {
    if (!gotoMode) return;
    const k = (e: KeyboardEvent) => { if (e.key === "Escape") setGotoMode(false); };
    document.addEventListener("keydown", k);
    return () => document.removeEventListener("keydown", k);
  }, [gotoMode]);

  const pos = (e: { clientX: number; clientY: number }): [number, number] => {
    const r = cv.current!.getBoundingClientRect(), d = devicePixelRatio || 1;
    return [(e.clientX - r.left) * d, (e.clientY - r.top) * d];
  };
  const setView = (v: View) => { view.current = v; dirty.current = true; };

  /* Kolko: listener nie-pasywny, zeby preventDefault zatrzymal przewijanie strony. */
  useEffect(() => {
    const c = cv.current!;
    const wheel = (e: WheelEvent) => {
      e.preventDefault();
      if (!view.current) return;
      const [px, py] = pos(e);
      setView(zoomAt(view.current, c.width, c.height, px, py, Math.exp(-e.deltaY * 0.0015)));
    };
    c.addEventListener("wheel", wheel, { passive: false });
    return () => c.removeEventListener("wheel", wheel);
  }, []);

  const onPointerDown = (e: PointerEvent<HTMLCanvasElement>) => {
    const c = cv.current!, v = view.current;
    if (!v) return;
    const [px, py] = pos(e);
    if (gotoMode) {
      const [x, y] = toMap(v, c.width, c.height, px, py);
      const xs = Math.round(x), ys = Math.round(y);
      flora.map.setTarget({ x: xs, y: ys });
      flora.conn.send("goto", xs + " " + ys);
      setGotoMode(false);
      return;
    }
    drag.current = { px, py, cx: v.cx, cy: v.cy };
    c.setPointerCapture(e.pointerId);
  };
  const onPointerMove = (e: PointerEvent<HTMLCanvasElement>) => {
    const d = drag.current, v = view.current;
    if (!d || !v) return;
    const [px, py] = pos(e);
    setView({ ...v, cx: d.cx + (py - d.py) / v.ppm, cy: d.cy + (px - d.px) / v.ppm });
    setFollow(false);
  };

  const size = () => [cv.current!.width, cv.current!.height] as const;
  return (
    <div className="mapwrap">
      <div className="mapbar">
        {advanced && <button title="kwadrat 10 x 10 m wokol (0, 0)"
          onClick={() => { setFollow(false); setView(homeView(...size())); }}>10 x 10 m</button>}
        <button title="dopasuj widok do robota, palikow i obszaru"
          onClick={() => { setFollow(false); setView(fitView(flora.map, ...size())); }}>dopasuj</button>
        <button className={follow ? "on" : ""} title="widok jedzie za robotem"
          onClick={() => setFollow((f) => !f)}>za robotem</button>
        {advanced && <button title="czysci narysowane slady" onClick={() => flora.map.clearTrails()}>wyczysc slad</button>}
        {advanced && <button title="cmd/scan: obrot krokami w miejscu, szuka palikow"
          onClick={() => flora.conn.send("scan", "1")}>skanuj</button>}
        <button className={gotoMode ? "on" : ""}
          title="wlacz, potem kliknij na mapie: cmd/goto (wymaga pilot_en 1 i trybu pid)"
          onClick={() => setGotoMode((g) => !g)}>jedz do punktu</button>
        {advanced && POSE_VARIANTS.map((vr) => (
          <label key={vr.topic}>
            <input type="checkbox" checked={!!on[vr.topic]} onChange={(e) => {
              save("flora.map." + vr.topic, String(e.target.checked));
              setOn((o) => ({ ...o, [vr.topic]: e.target.checked }));
            }} />
            <span className="sw" style={{ background: vr.color }} />{vr.name}
          </label>
        ))}
      </div>
      <canvas ref={cv} className={"map" + (gotoMode ? " goto" : "")}
              onPointerDown={onPointerDown} onPointerMove={onPointerMove}
              onPointerUp={() => { drag.current = null; }} />
      <div className="mapinfo">
        {info}{gotoMode && "  |  TRYB JAZDY: kliknij punkt na mapie (Esc albo przycisk konczy)"}
      </div>
    </div>
  );
}
