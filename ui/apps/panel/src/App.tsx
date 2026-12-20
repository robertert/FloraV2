import { useEffect } from "react";
import { HashRouter, Navigate, Route, Routes } from "react-router-dom";
import { DriveControls } from "./components/DriveControls";
import { Header } from "./components/Header";
import { flora } from "./flora";
import { Detail } from "./views/Detail";
import { Overview } from "./views/Overview";

/* Strzalki = kierunek, spacja = STOP; nie w polach tekstowych. */
const KEYS: Record<string, "fwd" | "back" | "left" | "right" | "stop"> = {
  ArrowUp: "fwd", ArrowDown: "back", ArrowLeft: "left", ArrowRight: "right", " ": "stop",
};

export function App() {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const t = e.target as HTMLElement;
      if (["INPUT", "SELECT", "TEXTAREA"].includes(t.tagName)) return;
      const dir = KEYS[e.key];
      if (dir) { e.preventDefault(); flora.drive.set(dir); }
    };
    /* Karta w tle = przegladarka dlawi timery, dead-man i tak by zadzialal.
     * Lepiej zatrzymac jawnie niz czekac. */
    const onVis = () => { if (document.hidden && flora.drive.dir) flora.drive.stop(); };
    document.addEventListener("keydown", onKey);
    document.addEventListener("visibilitychange", onVis);
    return () => {
      document.removeEventListener("keydown", onKey);
      document.removeEventListener("visibilitychange", onVis);
    };
  }, []);

  return (
    <HashRouter>
      <Header />
      <div className="layout">
        <aside className="side"><DriveControls /></aside>
        <main>
          <Routes>
            <Route path="/" element={<Navigate to="/ogolny" replace />} />
            <Route path="/ogolny" element={<Overview />} />
            <Route path="/szczegoly" element={<Detail />} />
            <Route path="/szczegoly/:tab" element={<Detail />} />
            <Route path="*" element={<Navigate to="/ogolny" replace />} />
          </Routes>
        </main>
      </div>
    </HashRouter>
  );
}
