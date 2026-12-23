import { isFresh, robotBase, type RobotState } from "@flora/core";
import { useEffect, useState, type FormEvent } from "react";
import { NavLink } from "react-router-dom";
import { flora, load, save, useNow, useRobot } from "../flora";

/* Panel serwowany po HTTPS laczy sie przez to samo wejscie (Caddy przekazuje
 * /mqtt do brokera); lokalnie wprost na port 9001 (tools/dashboard/mosquitto.conf). */
const defaultUrl = location.protocol === "https:"
  ? "wss://" + location.host + "/mqtt"
  : "ws://" + (location.hostname || "localhost") + ":9001";

type PillCls = "ok" | "bad" | "warn" | "unk" | "";
interface Pill { text: string; cls: PillCls; title: string }

/** Pigulka z tematu live; bez swiezych danych przechodzi w "?". */
function livePill(s: RobotState, now: number, topic: string, label: string, title: string,
                  f: (d: never) => [PillCls, string]): Pill {
  const d = s.data[topic];
  if (d === undefined || !isFresh(s.lastSeen, topic, now)) return { text: label + ": ?", cls: "unk", title };
  const [cls, text] = f(d as never);
  return { text, cls, title };
}

function pills(s: RobotState, now: number): Pill[] {
  return [
    s.status === undefined
      ? { text: "bryla: ?", cls: "unk", title: "bryla: polaczenie z brokerem (status)" }
      : { text: "bryla: " + s.status, cls: s.status === "online" ? "ok" : "bad", title: "bryla: polaczenie z brokerem (status)" },
    s.headStatus === undefined
      ? { text: "glowica WiFi: ?", cls: "unk", title: "glowica: wlasne WiFi (headstatus)" }
      : { text: "glowica WiFi: " + s.headStatus, cls: s.headStatus === "online" ? "ok" : "bad", title: "glowica: wlasne WiFi (headstatus)" },
    livePill(s, now, "head/link", "UART", "lacze glowica - bryla po UART",
      (d: { up: boolean }) => [d.up ? "ok" : "bad", "UART: " + (d.up ? "ok" : "zerwany")]),
    livePill(s, now, "tele/mast", "maszt", "zasilanie masztu z glowica",
      (d: { on: boolean }) => [d.on ? "ok" : "warn", "maszt: " + (d.on ? "ON" : "OFF")]),
    livePill(s, now, "tele/power", "zasilanie", "napiecie i prad z INA226",
      (d: { v: number; a: number }) => ["", d.v.toFixed(1) + " V  " + (d.a ?? 0).toFixed(2) + " A"]),
    /* Zbiornik tylko z pola present - podlewanie publikuje na tym samym temacie. */
    livePill(s, now, "tele/water", "zbiornik", "czujnik wody w zbiorniku",
      (d: { present?: boolean }) => d.present === undefined ? ["unk", "zbiornik: ?"]
        : [d.present ? "ok" : "bad", "zbiornik: " + (d.present ? "woda" : "pusty")]),
    livePill(s, now, "tele/drive", "utyk", "zablokowane kolo",
      (d: { stall: string }) => d.stall && d.stall !== "none" ? ["bad", "UTYK: " + d.stall] : ["ok", "utyk: nie"]),
  ];
}

/** Po udanym polaczeniu prosimy przegladarke o zapis hasla (Chrome, Edge). */
function rememberCredentials(user: string, pass: string) {
  const w = window as unknown as { PasswordCredential?: new (o: object) => Credential };
  if (!user || !pass || !w.PasswordCredential || !navigator.credentials) return;
  try {
    const cred = new w.PasswordCredential({ id: user, password: pass, name: "Flora broker (" + user + ")" });
    navigator.credentials.store(cred).catch(() => {});
  } catch { /* przegladarka odmowila - zostaje zwykly formularz */ }
}

export function Header() {
  const now = useNow();
  const conn = useRobot((s) => s.conn);
  const connError = useRobot((s) => s.connError);
  const ack = useRobot((s) => s.lastAck);
  const strip = useRobot((s) => s);   // pigulki zaleza od wielu tematow
  const [showLogin, setShowLogin] = useState(false);
  /* Tylko w trybie deweloperskim: ?url=...&base=... (np. symulator, zrzuty
   * ekranu). W wersji produkcyjnej link nie moze podmienic brokera. */
  const q = import.meta.env.DEV ? new URLSearchParams(location.search) : null;
  const [url, setUrl] = useState(() => q?.get("url") ?? load("flora.url", defaultUrl));
  const [base, setBase] = useState(() => q?.get("base") ?? load("flora.base", "flora/robot1"));
  const [user, setUser] = useState(() => load("flora.user", ""));
  const [pass, setPass] = useState("");
  const [ver, setVer] = useState("");

  const doConnect = () => {
    save("flora.url", url); save("flora.base", base); save("flora.user", user);
    flora.conn.connect({ url, base: robotBase(base), user, pass });
  };

  useEffect(() => {
    /* Na serwerze broker wymaga loginu, a haslo z menedzera strona dostaje
     * dopiero po kliknieciu - wtedy czekamy na "Polacz". Lokalnie bez hasel. */
    if (location.protocol !== "https:" || (user && pass)) doConnect();
    fetch("version.txt", { cache: "no-store" })
      .then((r) => (r.ok ? r.text() : ""))
      .then((t) => { t = t.trim(); if (t && t.length < 40) setVer(t); })
      .catch(() => {});
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    if (conn === "connected") { setShowLogin(false); rememberCredentials(user, pass); }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [conn]);

  const onSubmit = (e: FormEvent) => { e.preventDefault(); doConnect(); };
  const connText = conn === "connected" ? "broker: polaczony"
    : connError ? "broker: " + connError
    : conn === "connecting" ? "broker: lacze..."
    : location.protocol === "https:" && !pass ? "broker: wpisz login i haslo" : "broker: rozlaczony";

  return (
    <header className="hdr">
      <h1>Flora {ver && <span className="ver" title="wersja serwera">serwer {ver}</span>}</h1>
      <nav className="viewsw">
        <NavLink to="/ogolny" title="najwazniejsze na jednej stronie, z mapa">Ogolny</NavLink>
        <NavLink to="/szczegoly" title="wszystkie dane">Szczegolowy</NavLink>
      </nav>
      {(conn !== "connected" || showLogin) && (
        /* Prawdziwy formularz z autocomplete - inaczej menedzery hasel
         * nie rozpoznaja logowania. */
        <form className="login" autoComplete="on" onSubmit={onSubmit}>
          <input value={url} onChange={(e) => setUrl(e.target.value)} title="adres brokera WebSocket" autoComplete="off" />
          <input value={base} onChange={(e) => setBase(e.target.value)} title="numer seryjny robota albo prefiks tematow" style={{ width: 130 }} autoComplete="off" />
          <input name="username" value={user} onChange={(e) => setUser(e.target.value)} placeholder="login"
                 style={{ width: 90 }} autoComplete="username" autoCapitalize="none" spellCheck={false} />
          <input name="password" type="password" value={pass} onChange={(e) => setPass(e.target.value)}
                 placeholder="haslo" style={{ width: 90 }} autoComplete="current-password" />
          <button type="submit">Polacz</button>
        </form>
      )}
      <div className="strip">
        <span className={"pill " + (conn === "connected" ? "ok" : "bad")} style={{ cursor: "pointer" }}
              title="klik: pokaz / schowaj logowanie" onClick={() => setShowLogin((v) => !v)}>{connText}</span>
        {pills(strip, now).map((p) => (
          <span key={p.title} className={"pill " + p.cls} title={p.title}>{p.text}</span>
        ))}
        {ack && (
          <span className="lastack" style={{ color: ack.ok ? "var(--ok)" : "var(--bad)" }}>
            {(ack.head ? "glowica " : "") + ack.cmd + ": " + ack.text}
          </span>
        )}
      </div>
    </header>
  );
}
