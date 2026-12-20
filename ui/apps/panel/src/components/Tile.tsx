import { isFresh, type Tile as TileData } from "@flora/core";
import type { ReactNode } from "react";
import { useNow, useRobot } from "../flora";

interface Props {
  label: string;
  tile: TileData;
  /** Kafelek blednie, gdy zaden z tych tematow nie plynie. */
  topics: string[];
  children?: ReactNode;
}

export function Tile({ label, tile, topics, children }: Props) {
  const now = useNow(1000);
  const lastSeen = useRobot((s) => s.lastSeen);
  const fresh = topics.some((t) => isFresh(lastSeen, t, now));
  return (
    <section className={["tile", tile.level, fresh ? "" : "stale"].filter(Boolean).join(" ")}>
      <div className="lbl">{label}</div>
      {children}
      <div className="big">
        {tile.big ?? "-"}
        {tile.unit && <small> {tile.unit}</small>}
      </div>
      <div className="sub">{tile.sub.length ? tile.sub.join("  |  ") : " "}</div>
    </section>
  );
}

/** Igla kompasu; deg null = brak danych (igla na polnocy, wyszarzona przez kafelek). */
export function Compass({ deg }: { deg: number | null }) {
  return (
    <svg className="compass" viewBox="-50 -50 100 100" aria-hidden="true">
      <circle r="46" fill="none" stroke="var(--line)" strokeWidth="3" />
      <text y="-30" textAnchor="middle" fontSize="14" fill="var(--muted)">N</text>
      <g transform={`rotate(${(deg ?? 0).toFixed(1)})`}>
        <polygon points="0,-38 7,0 -7,0" fill="var(--accent)" />
        <polygon points="0,38 7,0 -7,0" fill="#2f3742" />
      </g>
    </svg>
  );
}
