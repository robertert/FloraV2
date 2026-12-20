/** Wszystkie tematy JSON jako surowe karty - takze te bez wlasnej karty (tele/rec, tele/spool...). */
import { Card } from "../../components/ui";
import { useRobot } from "../../flora";

const GROUPS: [string, string][] = [
  ["tele/", "Bryla (tele/*)"],
  ["head/", "Glowica (head/*)"],
  ["config", "Ustawienia (config*)"],
];

export function TopicsTab() {
  const topics = useRobot((s) => Object.keys(s.data).sort().join("\n")).split("\n").filter(Boolean);
  const other = topics.filter((t) => !GROUPS.some(([p]) => t.startsWith(p)));
  return (
    <div className="grid">
      {[...GROUPS, ...(other.length ? [["", "Inne"] as [string, string]] : [])].map(([prefix, title]) => {
        const list = prefix ? topics.filter((t) => t.startsWith(prefix)) : other;
        if (!list.length) return null;
        return [
          <div key={"h:" + title} className="subhead">{title}</div>,
          ...list.map((t) => <Card key={t} title={t} topic={t} />),
        ];
      })}
      {!topics.length && <p className="note wide">czekam na dane</p>}
    </div>
  );
}
