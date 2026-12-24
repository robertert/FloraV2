import { SONAR_STATUS, type TeleSonar } from "@flora/core";
import { useEffect, useRef, useState } from "react";
import { Card, Sparkline } from "../../components/ui";
import { flora, useRobot } from "../../flora";

const SONAR_BAR_MM = 3000;     /* pelny pasek = 3 m */
const SONAR_FLASH_MM = 80;     /* skok, przy ktorym kafelek miga */
const SONAR_STATS_N = 20;      /* rozrzut z ostatnich N publikacji */
const SONARS = [
  { k: "a", where: "J8 / GPIO14" },
  { k: "b", where: "J9 / GPIO21" },
  { k: "c", where: "J10 / GPIO47" },
] as const;

function Sonar({ k, where, d }: { k: "a" | "b" | "c"; where: string; d: TeleSonar | undefined }) {
  const mm = d?.[`mm_${k}`];
  const near = d?.[`near_${k}`];
  /* Bez pola statusu (stary firmware wysylal samo "mm") nie udajemy "ok". */
  const st = d?.[`st_${k}`] ?? (typeof mm === "number" ? "ok" : mm === null ? "echo" : "nodata");
  const [label, cls] = SONAR_STATUS[st] ?? [st, "bad"];
  const [flash, setFlash] = useState(false);
  const prev = useRef<number | null>(null);
  useEffect(() => {
    if (typeof mm !== "number") return;
    if (prev.current !== null && Math.abs(mm - prev.current) > SONAR_FLASH_MM) {
      setFlash(true);
      const id = setTimeout(() => setFlash(false), 700);
      prev.current = mm;
      return () => clearTimeout(id);
    }
    prev.current = mm;
  }, [mm]);

  const h = (flora.series.get("tele/sonar:mm_" + k)?.v ?? []).slice(-SONAR_STATS_N);
  let stats = " ";
  if (h.length >= 3) {
    const mean = h.reduce((a, b) => a + b, 0) / h.length;
    const sd = Math.sqrt(h.reduce((a, b) => a + (b - mean) ** 2, 0) / h.length);
    stats = "min " + (Math.min(...h) / 10).toFixed(1) + "  max " + (Math.max(...h) / 10).toFixed(1) +
      "  rozrzut " + sd.toFixed(0) + " mm";
  }
  if (typeof near === "number") stats += "  najblizej " + (near / 10).toFixed(1);

  return (
    <div className={"sonar" + (st === "off" ? " off" : "") + (flash ? " flash" : "")}>
      <div className="head">
        <span><span className="name">{k.toUpperCase()}</span> <span className="where">{where}</span></span>
        <span className={"pill " + cls}>{label}</span>
      </div>
      <div className="val">{typeof mm === "number" ? <>{(mm / 10).toFixed(1)} <small>cm</small></> : "-"}</div>
      <div className="tbar"><div style={{ width: typeof mm === "number" ? Math.min(100, (mm / SONAR_BAR_MM) * 100) + "%" : 0 }} /></div>
      <div className="stats">{stats}</div>
      <Sparkline topic="tele/sonar" fields={["mm_" + k]} height={48} />
    </div>
  );
}

export function DriveTab() {
  const sonar = useRobot((s) => s.data["tele/sonar"]);
  const sel = sonar?.sonar_sel ?? "all";
  const pick = (v: string) => { flora.series.clear("tele/sonar"); flora.conn.send("sonar", v); };
  return (
    <div className="grid">
      <Card title="Naped" topic="tele/drive"><Sparkline topic="tele/drive" fields={["v_l_mm_s", "v_r_mm_s"]} /></Card>
      <Card title="Przeszkody (kamera glowicy)" topic="head/obstacles" />
      <Card title="Pozycja (EKF)" topic="tele/pose">
        <div className="row" style={{ marginTop: 0 }}>
          <button onClick={() => flora.conn.send("pose_reset", "")}>zeruj poze</button>
          <span className="muted small">x, y, kat = 0 tam, gdzie robot stoi</span>
        </div>
        <p className="note">Wykres: spos_mm, najwieksza niepewnosc pozycji. Rosnie z droga, spada po znaczniku.</p>
        <Sparkline topic="tele/pose" fields={["spos_mm"]} />
      </Card>
      <Card title="Orientacja (glowica)" topic="head/attitude"><Sparkline topic="head/attitude" fields={["hdg_deg"]} /></Card>
      <Card title="Dalmierze" topic="tele/sonar" wide kv={false}>
        <div className="row" style={{ margin: "0 0 8px" }}>
          test:
          {(["all", "a", "b", "c"] as const).map((v) => (
            <button key={v} className={sel === v ? "on" : ""} onClick={() => pick(v)}>
              {v === "all" ? "wszystkie" : "tylko " + v.toUpperCase()}
            </button>
          ))}
          {typeof sonar?.sound_m_s === "number" && <span className="muted">dzwiek {sonar.sound_m_s.toFixed(1)} m/s</span>}
        </div>
        <div className="sonars">{SONARS.map((s) => <Sonar key={s.k} k={s.k} where={s.where} d={sonar} />)}</div>
        <p className="note">
          Zbliz dlon do czujnika - jego kafelek mignie. Strefa martwa ponizej 20 cm daje "za blisko".
          Duza liczba to mediana z 5 pomiarow (0,5 s), "najblizej" to minimum z nich. Straznik napedu bierze drugi najblizszy, zeby pojedynczy blad go nie zatrzymal.</p>
      </Card>
    </div>
  );
}
