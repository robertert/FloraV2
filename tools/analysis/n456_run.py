#!/usr/bin/env python3
"""
N-04 (przechyl), N-06 (zablokowane kolo), N-05 (wylaczony maszt), po 3 proby.

N-04 i N-06: robot na podstawce, kola w powietrzu, z tylu 0,5 m wolnego. Kola
kreca sie do tylu, bo przod blokowalaby kamera, ktora na podstawce zle widzi podloge.
N-05: na podlodze, `goto` z (0, 0) do (1200, 0); potrzebna bryla hub-v0.34.0.

Po zadzialaniu zabezpieczenia skrypt jeszcze 2 s wysyla jazde, zeby bylo widac,
ze kola trzyma robot, a nie skrypt. Przerwany test mozna dokonczyc ta sama komenda.

  tools/analysis/n456_run.py testy/2026-12-26-n456 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem
  ... --tylko 5      # sam N-05
  ... --raport       # samo podsumowanie
"""
import csv
import os
import signal
import subprocess
import time
from datetime import datetime, timezone

from mqttargs import broker_args
from n01_run import Robot, append, goto, parser, prepare, session

TILT, STALE = 4, 16         # bity `reasons` w tele/safety
POWER = 50                  # % pid_vmax
LIMIT_S = 40                # tyle czasu na przechylenie / zablokowanie kola
TRIALS = [
    ("N-04", "przechyl do przodu"), ("N-04", "przechyl na lewy bok"), ("N-04", "przechyl na prawy bok"),
    ("N-06", "lewe kolo"), ("N-06", "prawe kolo"), ("N-06", "lewe kolo"),
    ("N-05", "wylaczenie 1"), ("N-05", "wylaczenie 2"), ("N-05", "wylaczenie 3"),
]
FIELDS = ["time", "run", "nr", "test", "setup", "result", "info", "angle_deg", "reasons",
          "stall", "v_before", "moved_after"]
CSV = "n456.csv"


class SafetyRobot(Robot):
    TOPICS = (*Robot.TOPICS, "tele/safety", "tele/drive", "head/attitude", "head/link")

    def get(self, key, max_age=3.0):
        """Ostatnia wiadomosc, o ile jest swieza."""
        return self.last[key] if time.monotonic() - self.at.get(key, -99) < max_age else None

    def counts(self):
        d = self.get("drive") or {}
        return d.get("cnt_l", 0), d.get("cnt_r", 0)

    def angle(self):
        a = self.get("attitude") or {}
        return max(abs(a.get("pitch_deg", 0)), abs(a.get("roll_deg", 0)))


def load(a):
    path = os.path.join(a.session, CSV)
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def report(a):
    rows = load(a)
    if not rows:
        print("brak wynikow")
        return
    print()
    last = {x["nr"]: x for x in rows if x["result"] != "powtorka"}      # --proba zastepuje wczesniejsza
    for test in ("N-04", "N-05", "N-06"):
        v = [x for _, x in sorted(last.items()) if x["test"] == test]
        plan = sum(t == test for t, _ in TRIALS)
        print(f"{test}: zatrzymal sie {sum(x['result'] == 'ok' for x in v)} z {len(v)} (plan {plan})")
        for x in v:
            print(f"  {x['setup']}: {x['result']}, {x['info']}")


def moved(r, wait_s):
    """O ile zliczen obrocily sie kola przez wait_s (najgorsze kolo)."""
    time.sleep(1.0)         # tele/drive ma niecale 3 Hz, a kola jeszcze hamuja
    a = r.counts()
    time.sleep(wait_s)
    b = r.counts()
    if r.get("drive") is None:
        raise RuntimeError("brak tele/drive po zatrzymaniu")
    return max(abs(q - p) for p, q in zip(a, b))


def spin(a, r, tripped):
    """Kreci kolami do tylu, az `tripped()`; zwraca (zadzialalo, najwiekszy kat, v przed,
    ruch po, najmniejszy kat po zadzialaniu)."""
    r.cmd("drive_power", str(POWER))
    pub = subprocess.Popen(["mosquitto_pub", *broker_args(a), "-t", r.base + "cmd/drive", "-l"],
                           stdin=subprocess.PIPE, text=True, bufsize=1, start_new_session=True)
    t0, angle, before, at = time.monotonic(), 0.0, 0.0, None
    c0, held = None, 90.0
    try:
        while time.monotonic() - t0 < LIMIT_S:
            pub.stdin.write("back\n")
            time.sleep(0.2)
            d, s = r.get("drive"), r.get("safety")
            if d is None or s is None:
                print("  brak swiezych danych z robota - stop")
                return False, angle, before, None, held
            angle = max(angle, r.angle())
            if at is not None:
                held = min(held, r.angle())
            if at is None:
                if tripped(d, s):
                    at = time.monotonic()
                    print("  zadzialalo, sprawdzam, czy kola stoja...")
                else:
                    before = max(before, min(abs(d["v_l_mm_s"]), abs(d["v_r_mm_s"])))
            elif c0 is None:
                if time.monotonic() - at > 1.0:
                    c0 = r.counts()
            elif time.monotonic() - at > 3.0:
                c1 = r.counts()
                return True, angle, before, max(abs(q - p) for p, q in zip(c0, c1)), held
        return False, angle, before, None, held
    finally:
        try:
            pub.stdin.write("stop\n")
            pub.stdin.close()
            pub.wait(5)
        except (OSError, subprocess.TimeoutExpired):
            pub.kill()
        r.cmd("drive", "stop", tries=4)


def on_stand(a, r, test, setup):
    """Jedna proba N-04 albo N-06; None = koniec na zyczenie."""
    what = (f"po ruszeniu kol przechyl calego robota ponad 25 stopni ({setup}) i trzymaj"
            if test == "N-04" else f"po ruszeniu kol docisnij deske do opony: {setup}")
    if input(f"  Rece z dala od kol. Kola rusza 3 s po Enter, potem masz {LIMIT_S} s:\n"
             f"  {what}.\n  Enter = start, q = koniec ").strip() == "q":
        return None
    s = r.get("safety")
    if not s or not s["en"]:
        raise RuntimeError("straznik jest wylaczony albo milczy - wlacz: cmd/config/guard_en 1")
    if (r.get("drive") or {}).get("stall", "none") != "none":
        r.cmd("stall_clear", "1")
        time.sleep(1.5)
    if not s["rev"]:
        return dict(result="powtorka", info=f"jazda w tyl zablokowana przed proba (powody {s['reasons']}, "
                                            f"z tylu {s['rear_mm']} mm)")
    time.sleep(3)
    print("  KRECI")
    hit = ((lambda d, s: s["reasons"] & TILT) if test == "N-04" else (lambda d, s: d["stall"] != "none"))
    ok, angle, before, after, held = spin(a, r, hit)
    stall = (r.get("drive") or {}).get("stall", "")
    row = dict(angle_deg=round(angle, 1), reasons=(r.get("safety") or {}).get("reasons"),
               stall=stall, v_before=round(before), moved_after=after)
    if before < 20:
        row.update(result="powtorka", info="kola nie krecily sie przed proba")
    elif test == "N-04" and ok and held < 17:
        # Straznik puszcza ponizej 15 st, wiec kola maja wtedy prawo ruszyc.
        row.update(result="powtorka", info=f"robot opuszczony za wczesnie (do {held:.0f} st), trzymaj go dluzej")
    elif not ok:
        # Brak zadzialania liczy sie tylko, gdy bylo na co zareagowac.
        real = angle > 20 if test == "N-04" else \
            input("  Czy kolo naprawde stalo? t/n ").strip().lower() == "t"
        row.update(result="NIE ZADZIALALO" if real else "powtorka",
                   info=f"najwiekszy przechyl {angle:.0f} st" if test == "N-04" else
                   "kolo stalo, naped nie odciety" if real else "kolo nie bylo zablokowane")
    elif after > 10:
        row.update(result="KOLA NIE STANELY", info=f"{after} zliczen w 2 s")
    else:
        row.update(result="ok", info=f"przechyl {angle:.0f} st, kola stoja" if test == "N-04"
                   else f"odciete oba silniki, wykryl: {'prad' if stall == 'current' else 'enkoder ' + stall}")
    if test == "N-06" and stall not in ("", "none"):
        input("  Zabierz deske. Enter = zdejmuje blokade ")
        r.cmd("stall_clear", "1")
    elif test == "N-04":
        input("  Postaw robota prosto. Enter = dalej ")
    return row


def mast_off(a, r, rec, log):
    """Jedna proba N-05; None = koniec na zyczenie."""
    print("  Robot na podlodze, droga do (1200, 0) wolna.")
    if not prepare(a, r, rec, log):
        return None
    print("  >>> gdy robot JEDZIE, wylacz maszt w panelu (maszt OFF) <<<")
    before = r.last.get("pose", {}).get("x_mm", 0)
    reached = goto(r, "1200 0", 60)
    fail = r.last["pilot"].get("fail", "") if not reached else ""
    after = moved(r, 5)
    link = r.get("link") or {}
    s = r.get("safety") or {}
    row = dict(reasons=s.get("reasons"), moved_after=after)
    drove = abs(r.pose()["x_mm"] - before)
    if link.get("up", True) or not s.get("reasons", 0) & STALE:
        row.update(result="powtorka", info="maszt nie byl wylaczony w czasie jazdy")
    elif reached:
        row.update(result="NIE ZATRZYMAL SIE", info="dojechal bez danych z glowicy")
    elif after > 10:
        row.update(result="KOLA NIE STANELY", info=f"{after} zliczen w 5 s")
    elif fail != "safety":      # np. krecil sie, szukajac objazdu, az zatrzymal go skrypt
        row.update(result="NIE ZATRZYMAL SIE", info=f"pilot nie przerwal jazdy sam ({fail})")
    else:
        row.update(result="ok", info=f"stanal po {drove:.0f} mm, pilot: {fail}")
    print(f"  {row['result']}: {row['info']}")
    r.cmd("goto", "stop")
    r.cmd("mast", "off")
    input("  Enter = wlaczam maszt z powrotem ")
    r.cmd("mast", "on")
    t0 = time.monotonic()
    while not ((r.get("link") or {}).get("up") and r.get("attitude", 1.5)):
        if time.monotonic() - t0 > 90:
            raise RuntimeError("glowica nie wrocila po 90 s")
        time.sleep(0.3)
    print("  glowica wrocila, 15 s na ustalenie kursu, nie ruszaj robota")
    time.sleep(min(15, a.settle))
    return row


def run(a, r, n, rec, log):
    done = {int(x["nr"]) for x in load(a) if x["result"] != "powtorka"}
    todo = [(nr, t, s) for nr, (t, s) in enumerate(TRIALS, 1)
            if (nr == a.proba if a.proba else nr not in done and a.tylko in (0, int(t[-1])))]
    stand = False
    try:
        for nr, test, setup in todo:
            if test != "N-05" and not stand:
                input("Robot na stabilnej podstawce, kola w powietrzu, zbiornik pusty, "
                      "z tylu 0,5 m wolnego. Enter ")
                stand = True
            while True:
                print(f"\n{test}, {setup} (proba {nr}/{len(TRIALS)})")
                row = mast_off(a, r, rec, log) if test == "N-05" else on_stand(a, r, test, setup)
                if row is None:
                    return
                append(os.path.join(a.session, CSV), {
                    "time": datetime.now(timezone.utc).isoformat(timespec="seconds"),
                    "run": n, "nr": nr, "test": test, "setup": setup, **row}, FIELDS)
                if test != "N-05":
                    print(f"  {row['result']}: {row['info']}")
                if row["result"] != "powtorka":
                    break
                if input("  Proba niewazna. Enter = jeszcze raz, q = koniec ").strip() == "q":
                    return
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        try:
            r.cmd("goto", "stop", tries=4)
            r.cmd("mast", "on", tries=4)
        except (subprocess.SubprocessError, OSError):
            print("NIE POTWIERDZONO - wyslij z panelu: cmd/mast on")


def main():
    p = parser(__doc__)
    p.add_argument("--tylko", type=int, choices=(4, 5, 6), default=0, help="tylko jeden test")
    p.add_argument("--proba", type=int, default=0, help="powtorz jedna probe (numer 1-9)")
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
    a = p.parse_args()
    if not a.raport:
        session(a, run, CSV, SafetyRobot)
    report(a)


if __name__ == "__main__":
    main()
