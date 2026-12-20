/**
 * Widok szczegolowy: zakladki jak w starym panelu plus Automatyka (nowa)
 * i Tematy (wszystko surowo). Ostatnia zakladka pamietana w przegladarce.
 */
import { isSilent } from "@flora/core";
import { useEffect, type ReactNode } from "react";
import { NavLink, Navigate, useParams } from "react-router-dom";
import { RobotMap } from "../components/RobotMap";
import { load, save, useNow, useRobot } from "../flora";
import { AutoTab } from "./tabs/Auto";
import { CalibTab } from "./tabs/Calib";
import { DriveTab } from "./tabs/Drive";
import { LogsTab } from "./tabs/Logs";
import { ServiceTab } from "./tabs/Service";
import { TopicsTab } from "./tabs/Topics";
import { BodyTab, HeadTab } from "./tabs/Units";

interface TabDef { id: string; title: string; el: () => ReactNode; live?: string[] }

/* live: strumienie tej zakladki; kropka na zakladce, gdy ktorys plynal i ucichl
 * (temat, ktory nigdy nie przyszedl - np. brak czujnika - nie krzyczy). */
const TABS: TabDef[] = [
  { id: "jazda", title: "Jazda", el: () => <DriveTab />,
    live: ["tele/drive", "head/obstacles", "tele/pose", "head/attitude", "tele/sonar"] },
  { id: "mapa", title: "Mapa", el: () => <div className="maptab"><RobotMap advanced /></div>, live: ["tele/pose"] },
  { id: "automatyka", title: "Automatyka", el: () => <AutoTab />,
    live: ["tele/safety", "tele/pilot", "tele/mission", "tele/water", "tele/energy"] },
  { id: "bryla", title: "Bryla (dol)", el: () => <BodyTab />,
    live: ["tele/power", "tele/soil", "tele/water", "tele/pump", "tele/mast", "tele/temp", "tele/nav_sun", "tele/sys"] },
  { id: "glowica", title: "Glowica (gora)", el: () => <HeadTab />,
    live: ["head/link", "head/status", "head/attitude", "head/mag", "head/sun", "head/weather", "head/obstacles", "head/tags", "head/cam"] },
  { id: "kalibracje", title: "Kalibracje", el: () => <CalibTab /> },
  { id: "serwis", title: "Serwis", el: () => <ServiceTab /> },
  { id: "logi", title: "Logi", el: () => <LogsTab /> },
  { id: "tematy", title: "Tematy", el: () => <TopicsTab /> },
];

function TabNav() {
  const now = useNow(1000);
  const lastSeen = useRobot((s) => s.lastSeen);
  return (
    <nav className="tabs">
      {TABS.map((t) => {
        const warn = t.live?.some((tp) => isSilent(lastSeen, tp, now));
        return (
          <NavLink key={t.id} to={"/szczegoly/" + t.id} className={warn ? "warn" : ""}
                   title={warn ? "czesc danych w tej zakladce przestala plynac" : undefined}>{t.title}</NavLink>
        );
      })}
    </nav>
  );
}

export function Detail() {
  const { tab } = useParams();
  const def = TABS.find((t) => t.id === tab);
  useEffect(() => { if (def) save("flora.dtab", def.id); }, [def]);
  if (!def) {
    const last = load("flora.dtab", TABS[0]!.id);
    return <Navigate to={"/szczegoly/" + (TABS.some((t) => t.id === last) ? last : TABS[0]!.id)} replace />;
  }
  return (
    <>
      <TabNav />
      {def.el()}
    </>
  );
}
