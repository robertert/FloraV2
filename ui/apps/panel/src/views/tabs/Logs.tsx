import { useState } from "react";
import { flora, rawLog, useNow, useRobot } from "../../flora";

export function LogsTab() {
  useNow(500);   /* surowy log odswiezany dwa razy na sekunde, nie przy kazdej wiadomosci */
  const logs = useRobot((s) => s.logs);
  const [src, setSrc] = useState("");
  const [filter, setFilter] = useState("");
  const [paused, setPaused] = useState(rawLog.paused);
  const raw = rawLog.lines.filter((l) => !filter || l.rel.includes(filter));
  const shown = logs.filter((l) => !src || l.src === src);

  return (
    <div className="grid">
      <section className="card wide">
        <h2>Logi robota
          <span className="row" style={{ marginTop: 0 }}>
            <select value={src} onChange={(e) => setSrc(e.target.value)} className="small">
              <option value="">bryla + glowica</option>
              <option value="bryla">tylko bryla</option>
              <option value="glowica">tylko glowica</option>
              <option value="kamera">tylko modul kamery</option>
            </select>
            <button className="small" onClick={() => flora.store.setState({ logs: [] })}>wyczysc</button>
          </span>
        </h2>
        <div className="robotlog">
          {shown.length ? shown.map((l) => (
            /* t_ms to czas od startu jednostki, nie zegar - robot nie zna godziny. */
            <div key={l.id} className={l.line.lvl}>
              {new Date(l.t).toLocaleTimeString()}  {l.src.padEnd(7)} {l.line.lvl} [{(l.line.t_ms / 1000).toFixed(1)} s] {l.line.tag ? l.line.tag + ": " : ""}{l.line.msg}
            </div>
          )) : <div className="muted">brak - bryla i glowica wysylaja zawsze W i E, caly start po polaczeniu, a wiecej na zadanie (Serwis: poziom logow)</div>}
        </div>
      </section>
      <section className="card wide">
        <h2>Surowe wiadomosci</h2>
        <div className="row" style={{ margin: "0 0 6px" }}>
          <input value={filter} onChange={(e) => setFilter(e.target.value)} placeholder="filtr tematu, np. head/" />
          <button className={paused ? "on" : ""} onClick={() => { rawLog.paused = !paused; setPaused(!paused); }}>pauza</button>
          <button onClick={() => { rawLog.lines.length = 0; }}>wyczysc</button>
        </div>
        <div className="rawlog">
          {raw.slice(-200).reverse().map((l) => (
            <div key={l.id}><span className="t">{new Date(l.t).toLocaleTimeString()} {l.rel} </span>{l.text}</div>
          ))}
        </div>
      </section>
    </div>
  );
}
