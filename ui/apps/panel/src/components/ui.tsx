/**
 * Klocki widoku szczegolowego. Karta zna swoj temat i rodzaj:
 *   live  - strumien okresowy; po ciszy gasna dane, wiek robi sie czerwony,
 *   state - ostatni stan (retain, po zdarzeniu); cisza normalna, nie gasnie.
 * Karta bez tematu to karta samych przyciskow (klasa action).
 */
import { OTA_ACTIVE, agoText, isSilent, isStateTopic } from "@flora/core";
import { useEffect, useRef, useState, type ReactNode } from "react";
import uPlot from "uplot";
import "uplot/dist/uPlot.min.css";
import { flora, useNow, useRobot } from "../flora";

export function fmt(v: unknown): string {
  if (v === null) return "brak";
  if (Array.isArray(v)) return v.map((x) => (typeof x === "object" && x !== null ? JSON.stringify(x) : fmt(x))).join(", ");
  /* Male wartosci (np. bocznik 0.002 ohm) w 3 cyfrach znaczacych - toFixed(2) dawal "0.00". */
  if (typeof v === "number") {
    return Number.isInteger(v) ? String(v) : Math.abs(v) < 1 ? String(+v.toPrecision(3)) : v.toFixed(2);
  }
  if (typeof v === "object") return JSON.stringify(v);
  return String(v);
}

const OK_RESETS = ["power_on", "software", "external", "usb"];
function valueColor(k: string, v: unknown): string | undefined {
  if (v === true) return "var(--ok)";
  if (v === false || v === "dry" || (k === "stall" && v !== "none") || (k === "reset" && !OK_RESETS.includes(String(v)))) {
    return "var(--bad)";
  }
  return undefined;
}

/** Pola obiektu jako dwie kolumny: nazwa | wartosc. */
export function Kv({ data, skip = [] }: { data: Record<string, unknown> | undefined; skip?: string[] }) {
  if (!data) return null;
  return (
    <div className="kv">
      {Object.entries(data).filter(([k]) => !skip.includes(k)).flatMap(([k, v]) => [
        <span key={k + ":k"}>{k}</span>,
        <span key={k + ":v"} style={{ color: valueColor(k, v) }}>{fmt(v)}</span>,
      ])}
    </div>
  );
}

interface CardProps {
  title: ReactNode;
  topic?: string;
  /** Domyslnie z nazwy tematu (isStateTopic). */
  kind?: "live" | "state";
  wide?: boolean;
  /** false = bez listy pol (np. karta z wlasnym widokiem). */
  kv?: boolean;
  skip?: string[];
  children?: ReactNode;
}

export function Card({ title, topic, kind, wide, kv = true, skip, children }: CardProps) {
  const now = useNow(1000);
  const data = useRobot((s) => (topic ? (s.data[topic] as Record<string, unknown> | undefined) : undefined));
  const seen = useRobot((s) => (topic ? s.lastSeen[topic] : undefined));
  const lastSeen = useRobot((s) => s.lastSeen);
  const live = topic ? (kind ?? (isStateTopic(topic) ? "state" : "live")) === "live" : false;

  let age = "", stale = false, silent = false;
  if (topic) {
    if (seen === undefined) { age = live ? "brak danych" : "jeszcze nie bylo"; stale = live; }
    else {
      const s = (now - seen) / 1000;
      silent = live && isSilent(lastSeen, topic, now);
      stale = silent;
      age = silent ? "cisza " + agoText(s) : s < 1 ? "teraz" : (live ? "" : "ostatnio ") + agoText(s) + " temu";
    }
  }
  const cls = ["card", topic ? "" : "action", wide ? "wide" : "", stale ? "stale" : ""].filter(Boolean).join(" ");
  return (
    <section className={cls}>
      <h2>{title}{topic && <span className={"age" + (silent ? " bad" : "")}>{age}</span>}</h2>
      {children}
      {topic && kv && <div className="data"><Kv data={data} skip={skip} /></div>}
    </section>
  );
}

const COLORS = ["#4c9aff", "#f0883e"];

/**
 * Wykres ostatnich wartosci pol tematu (flora.series). Kilka pol = kilka
 * linii w tych samych osiach (np. zadana i pomiar).
 */
export function Sparkline({ topic, fields, height = 64 }: { topic: string; fields: string[]; height?: number }) {
  const ref = useRef<HTMLDivElement>(null);
  const key = fields.join(",");
  useEffect(() => {
    const el = ref.current!;
    const fs = key.split(",");
    const build = (): uPlot.AlignedData => {
      const first = flora.series.get(topic + ":" + fs[0]);
      const t = first?.t ?? [];
      const last = t.length ? t[t.length - 1]! : 0;
      const xs = t.map((x) => (x - last) / 1000);
      return [xs, ...fs.map((f) => {
        const v = flora.series.get(topic + ":" + f)?.v ?? [];
        const pad = xs.length - v.length;   /* pole pojawilo sie pozniej - wyrownanie od konca */
        return xs.map((_, i) => (i - pad >= 0 ? v[i - pad]! : null));
      })];
    };
    const u = new uPlot({
      width: el.clientWidth || 240, height,
      legend: { show: false }, cursor: { show: false },
      scales: { x: { time: false } },
      axes: [
        { show: false },
        { stroke: "#8a94a0", size: 42, font: "10px ui-monospace, monospace", ticks: { show: false },
          grid: { stroke: "#232a32", width: 1 } },
      ],
      series: [{}, ...fs.map((f, i) => ({ label: f, stroke: COLORS[i % COLORS.length], width: 1.5, spanGaps: true,
                                         points: { show: false } }))],
    }, build(), el);
    let ver = -1;
    const id = setInterval(() => {
      if (flora.series.version !== ver) { ver = flora.series.version; u.setData(build()); }
    }, 250);
    const ro = new ResizeObserver(() => u.setSize({ width: el.clientWidth, height }));
    ro.observe(el);
    return () => { clearInterval(id); ro.disconnect(); u.destroy(); };
  }, [topic, key, height]);
  return <div className="spark" ref={ref} />;
}

/** Dwa klikniecia zamiast okna potwierdzenia: pierwsze uzbraja na 3 s. */
export function ArmedButton({ label, onConfirm, danger = true }: { label: string; onConfirm: () => void; danger?: boolean }) {
  const [armed, setArmed] = useState(false);
  useEffect(() => {
    if (!armed) return;
    const id = setTimeout(() => setArmed(false), 3000);
    return () => clearTimeout(id);
  }, [armed]);
  return (
    <button className={danger ? "danger" : ""} onClick={() => {
      if (armed) { setArmed(false); onConfirm(); } else setArmed(true);
    }}>{armed ? "na pewno? kliknij jeszcze raz" : label}</button>
  );
}

/**
 * Pole liczbowe zsynchronizowane z robotem: pokazuje wartosc z retain, ale
 * nie nadpisuje pola, w ktorym ktos wlasnie pisze. Wysyla po zmianie
 * (Enter albo wyjscie z pola).
 */
export function NumField({ value, onCommit, step = "any", width = 70 }:
  { value: number | undefined; onCommit: (v: string) => void; step?: string; width?: number }) {
  const [text, setText] = useState(value === undefined ? "" : String(value));
  /* Biezacy tekst tez w refie: blur zaraz po wpisaniu (Enter) widzialby w stanie stara wartosc. */
  const cur = useRef(text);
  const focused = useRef(false);
  const put = (t: string) => { cur.current = t; setText(t); };
  useEffect(() => { if (!focused.current) put(value === undefined ? "" : String(value)); }, [value]);
  return (
    <input type="number" step={step} style={{ width }} value={text}
           onFocus={() => { focused.current = true; }}
           onBlur={() => {
             focused.current = false;
             const t = cur.current;
             if (t !== "" && Number(t) !== value) onCommit(t);
           }}
           onChange={(e) => put(e.target.value)}
           onKeyDown={(e) => { if (e.key === "Enter") (e.target as HTMLInputElement).blur(); }} />
  );
}

/**
 * Grupa parametrow z retain (np. config_guard) jako edytowalne pola.
 * Zapis: cmd/config/<klucz>; zakresy pilnuje bryla (hub_autocfg.c) i odpowiada ack.
 */
export function ParamCard({ title, topic, skip = [], note }: { title: string; topic: string; skip?: string[]; note?: string }) {
  const data = useRobot((s) => s.data[topic] as Record<string, unknown> | undefined);
  return (
    <Card title={title} topic={topic} kind="state" kv={false}>
      {note && <p className="note" style={{ margin: "0 0 6px" }}>{note}</p>}
      {data ? (
        <div className="params">
          {Object.entries(data).filter(([k, v]) => typeof v === "number" && !skip.includes(k)).map(([k, v]) => (
            <label key={k}>
              <span>{k}</span>
              <NumField value={v as number} onCommit={(x) => flora.conn.send("config/" + k, x)} />
            </label>
          ))}
          {Object.entries(data).filter(([k, v]) => typeof v !== "number" && !skip.includes(k)).map(([k, v]) => (
            <label key={k}><span>{k}</span><span className="muted">{fmt(v)}</span></label>
          ))}
        </div>
      ) : <p className="note">czekam na {topic}</p>}
    </Card>
  );
}

/** Pasek postepu OTA, widoczny tylko w trakcie. */
export function OtaProgress({ topic }: { topic: string }) {
  const d = useRobot((s) => s.data[topic] as { state?: string; pct?: number } | undefined);
  const active = !!d?.state && OTA_ACTIVE.includes(d.state);
  return active ? <progress max={100} value={d?.pct ?? 0} style={{ width: "100%", marginTop: 6 }} /> : null;
}
