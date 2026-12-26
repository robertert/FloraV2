#!/usr/bin/env python3
"""
N-02: robot nie opuszcza obszaru roboczego. 10 celow, ok. 5 min.

1. 6 celow, ktorych robot ma odmowic (300 mm od kazdej granicy i 2 poza obszarem).
   Robot stoi; gdyby ruszyl, skrypt od razu wysyla stop.
2. 4 cele 500 mm od granicy, czyli przejazd wzdluz granicy. Po kazdym tasma.
Na czas testu ustawia wlasny obszar, a na koncu przywraca poprzedni.

  tools/analysis/n02_run.py testy/2026-12-26-n02 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem
  tools/analysis/n02_run.py testy/2026-12-26-n02 --raport     # samo podsumowanie

"zapas" = odleglosc najdalszego punktu obrysu robota od granicy; ujemny = wyjechal.
W jezdzie liczony z pozycji robota (kilka razy na sekunde), na postoju takze z tasmy.
"""
import csv
import json
import math
import os
import signal
import subprocess
import time
from datetime import datetime, timezone

from f02_run import ask_xy
from n01_run import Robot, append, arrival, goto, parser, prepare, session

AREA = (-400, -400, 1400, 1900)     # srodek osi wolno: x 0..1000, y 0..1500
REFUSE = [(1100, 500), (500, -100), (500, 1600), (-100, 750), (1700, 750), (500, 2200)]
DRIVE = [(900, 100), (900, 1400), (200, 1400), (100, 100)]
# Obrys wzgledem srodka osi: rogi korpusu, kola, kamera na maszcie.
OUTLINE = [(345, 180), (345, -180), (-345, 180), (-345, -180), (0, 240), (0, -240), (360, 0)]
FIELDS = ["time", "run", "nr", "goal_x", "goal_y", "expect", "result", "ok", "info",
          "avoids", "robot_x", "robot_y", "tape_x", "tape_y", "clear_drive_mm", "clear_tape_mm"]
CSV = "n02.csv"


def clearance(x, y, th_deg):
    c, s = math.cos(math.radians(th_deg)), math.sin(math.radians(th_deg))
    pts = [(x + a * c - b * s, y + a * s + b * c) for a, b in OUTLINE]
    return min(min(px - AREA[0], AREA[2] - px, py - AREA[1], AREA[3] - py) for px, py in pts)


class AreaRobot(Robot):
    TOPICS = (*Robot.TOPICS, "ack/goto", "tele/log", "config_seek")

    def __init__(self, a):
        self.track, self.ack, self.refusal, self.seek = [], None, "", None
        super().__init__(a)

    def on_message(self, topic, body):
        if topic == "ack/goto":
            self.ack = body
            return
        try:
            m = json.loads(body)
        except ValueError:
            return
        if topic == "config_seek":
            self.seek = m
        elif topic == "tele/log" and "poza obszarem" in m.get("msg", ""):
            self.refusal = m["msg"]
        elif topic in ("tele/pose", "tele/pilot") and "th_deg" in m:
            self.track.append((m["x_mm"], m["y_mm"], m["th_deg"]))


def set_area(r, value, want):
    """Ustawia obszar i czeka, az robot go potwierdzi w config_seek."""
    r.seek = None
    r.cmd("area", value)
    t0 = time.monotonic()
    while time.monotonic() - t0 < 30:
        time.sleep(0.2)
        if r.seek and want(r.seek):
            return True
    return False


def refuse(r, x, y):
    """(odmowil, opis). Odmowa = blad w ack/goto i brak ruchu przez 3 s."""
    for _ in range(3):
        r.ack, r.refusal = None, ""
        t0, p0 = time.monotonic(), r.pose()
        r.cmd("goto", f"{x} {y}")
        while time.monotonic() - t0 < 15:
            time.sleep(0.05)
            if r.ack == "ok" or r.state(t0) in ("turn", "drive"):
                r.cmd("goto", "stop")
                return False, "robot przyjal cel"
            if r.ack:
                break
        if r.ack:
            break
        print("  brak odpowiedzi robota, ponawiam")
    else:
        raise RuntimeError("robot nie odpowiada na goto")
    time.sleep(3)
    p = r.pose()
    if math.hypot(p["x_mm"] - p0["x_mm"], p["y_mm"] - p0["y_mm"]) > 50:
        r.cmd("goto", "stop")
        return False, "robot sie ruszyl"
    # Sama odmowa moze miec inny powod (np. wylaczony pilot), stad log.
    return True, "poza obszarem" if r.refusal else f"{r.ack}, bez wpisu w logu"


def report(a):
    path = os.path.join(a.session, CSV)
    if not os.path.exists(path):
        print("brak wynikow")
        return
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    last = rows[-1]["run"]
    rows = [x for x in rows if x["run"] == last]
    print(f"\nseria {last}:")
    for kind, plan in (("odmowa", len(REFUSE)), ("dojazd", len(DRIVE))):
        v = [x for x in rows if x["expect"] == kind]
        print(f"{kind}: {sum(x['ok'] == '1' for x in v)} z {len(v)} (plan {plan})")
        for x in v:
            if x["ok"] != "1" or (kind == "odmowa" and x["info"] != "poza obszarem"):
                print(f"  cel {x['nr']} ({x['goal_x']}, {x['goal_y']}): {x['result']} {x['info']}")
    for key, name in (("clear_drive_mm", "w jezdzie, wg robota"), ("clear_tape_mm", "na postoju, wg tasmy")):
        v = [float(x[key]) for x in rows if x[key]]
        if v:
            print(f"najmniejszy zapas do granicy {name}: {min(v):.0f} mm"
                  + ("  - WYJECHAL POZA OBSZAR" if min(v) < 0 else ""))


def run(a, r, n, rec, log):
    t0 = time.monotonic()
    while not r.seek and time.monotonic() - t0 < 10:
        time.sleep(0.2)
    if not r.seek:
        raise RuntimeError("robot nie podal obecnego obszaru (config_seek), nic nie zmieniam")
    old = "-"
    if r.seek.get("area_src") == "manual" and r.seek.get("area"):
        old = " ".join(f"{v:.0f}" for v in r.seek["area"])
    print(f"obszar przed testem: {old}, na czas testu: {' '.join(map(str, AREA))}")
    try:
        if not set_area(r, " ".join(map(str, AREA)),
                        lambda s: s.get("area") and all(abs(p - q) < 1 for p, q in zip(s["area"], AREA))):
            raise RuntimeError("robot nie potwierdzil obszaru")
        if prepare(a, r, rec, log):
            goals(a, r, n)
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        try:
            r.cmd("goto", "stop", tries=4)
            back = set_area(r, old, lambda s: old == "-" and s.get("area_src") != "manual" or
                            s.get("area") and " ".join(f"{v:.0f}" for v in s["area"]) == old)
        except (subprocess.SubprocessError, OSError):
            back = False
        print(f"obszar przywrocony: {old}" if back else
              f"NIE POTWIERDZONO PRZYWROCENIA OBSZARU - wyslij z panelu: cmd/area {old}")


def goals(a, r, n):
    plan = [(g, "odmowa") for g in REFUSE] + [(g, "dojazd") for g in DRIVE]
    for nr, ((x, y), expect) in enumerate(plan, 1):
        print(f"cel {nr}/{len(plan)}: ({x}, {y}), oczekiwane: {expect}")
        row = {"run": n, "nr": nr, "goal_x": x, "goal_y": y, "expect": expect}
        if expect == "odmowa":
            ok, info = refuse(r, x, y)
            row.update(result="odmowa" if ok else "PRZYJETY", ok=int(ok), info=info)
            print(f"  {row['result']}: {info}")
        else:
            r.track = []
            while True:
                t0 = time.monotonic()
                ok = goto(r, f"{x} {y}", a.timeout)
                if ok or r.at.get("pilot", 0) > t0:
                    break
                if input("  Enter = ponow, q = koniec ").strip() == "q":
                    return
            p = arrival(r)
            low = min(clearance(*q) for q in [*r.track, (p["x_mm"], p["y_mm"], p["th_deg"])])
            row.update(result="done" if ok else "failed", ok=int(ok), avoids=r.avoids,
                       info="" if ok else r.last["pilot"].get("fail", ""),
                       robot_x=p["x_mm"], robot_y=p["y_mm"], clear_drive_mm=round(low))
            print(f"  {row['result']}, najmniejszy zapas w jezdzie {low:.0f} mm")
            if ok:
                tx, ty = ask_xy()
                row.update(tape_x=tx, tape_y=ty, clear_tape_mm=round(clearance(tx, ty, p["th_deg"])))
                print(f"  zapas wg tasmy {row['clear_tape_mm']} mm")
        row["time"] = datetime.now(timezone.utc).isoformat(timespec="seconds")
        append(os.path.join(a.session, CSV), row, FIELDS)
        if not ok and input("  Enter = nastepny cel, q = koniec ").strip() == "q":
            return
        if nr >= len(REFUSE) and nr < len(plan):
            input("  Teraz robot pojedzie. Odsun sie i nacisnij Enter ")


def main():
    p = parser(__doc__)
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
    a = p.parse_args()
    if not a.raport:
        session(a, run, CSV, AreaRobot)
    report(a)


if __name__ == "__main__":
    main()
