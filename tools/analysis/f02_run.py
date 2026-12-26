#!/usr/bin/env python3
"""
F-02: 20 dojazdow `goto` do celow w prostokacie trasy (rogi, boki, srodek).

Jedzie sam od celu do celu. Zatrzymuje sie tylko w 5 zaznaczonych rogach, zeby
zmierzyc tasma prawdziwe polozenie. Kazdy cel zapisuje od razu w <sesja>/f02.csv,
wiec przerwana serie mozna dokonczyc ta sama komenda (bez resetu pozy).

  tools/analysis/f02_run.py testy/2026-12-26-f02 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem
  tools/analysis/f02_run.py testy/2026-12-26-f02 --raport     # samo podsumowanie

Nieudany dojazd tez jest wynikiem i zostaje w tabeli. Powtarzany jest tylko cel,
do ktorego robot w ogole nie ruszyl (np. komenda zginela po drodze).
"""
import csv
import math
import os
import statistics
import time
from datetime import datetime, timezone

from n01_run import append, arrival, goto, parser, prepare, session

# (x, y, pomiar tasma); kolejne cele co najmniej 500 mm od siebie, razem ok. 19 m.
TARGETS = [
    (500, 750, 0), (1000, 1500, 0), (200, 1500, 0), (1000, 0, 1),
    (500, 0, 0), (200, 750, 0), (1000, 750, 0), (1000, 1500, 1),
    (200, 1500, 0), (500, 750, 0), (1000, 0, 0), (0, 0, 1),
    (600, 1500, 0), (1000, 750, 0), (500, 0, 0), (200, 1500, 1),
    (1000, 1500, 0), (200, 750, 0), (1000, 0, 0), (0, 0, 1),
]
FIELDS = ["time", "run", "nr", "goal_x", "goal_y", "result", "fail", "time_s", "avoids",
          "robot_x", "robot_y", "robot_mm", "tape_x", "tape_y", "tape_mm", "pose_err_mm"]
CSV = "f02.csv"


def load(a):
    path = os.path.join(a.session, CSV)
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def ask_xy():
    while True:
        s = input("  TASMA: x y srodka osi kol (mm), np. 990 20 > ")
        try:
            x, y = (float(v) for v in s.replace(",", " ").split())
            return x, y
        except ValueError:
            print("  potrzebne sa dwie liczby")


def report(a):
    rows = load(a)
    if not rows:
        print("brak wynikow")
        return
    ok = [x for x in rows if x["result"] == "done"]
    print(f"\ndojechal: {len(ok)} z {len(rows)} (plan {len(TARGETS)})")
    for x in rows:
        if x["result"] != "done":
            print(f"  cel {x['nr']} ({x['goal_x']}, {x['goal_y']}): {x['result']} {x['fail']}")
    for key, name in (("robot_mm", "od celu wg robota"), ("tape_mm", "od celu wg tasmy"),
                      ("pose_err_mm", "blad pozycji (robot - tasma)")):
        v = [float(x[key]) for x in ok if x[key]]
        if v:
            print(f"{name}: srednio {statistics.mean(v):.0f}, najwiecej {max(v):.0f} mm (n = {len(v)})")
    if ok:
        print(f"czas dojazdu: srednio {statistics.mean(float(x['time_s']) for x in ok):.0f} s, "
              f"z objazdem {sum(int(float(x['avoids'])) > 0 for x in ok)}")


def run(a, r, n, rec, log):
    done = len(load(a))
    if done >= len(TARGETS):
        print("seria jest juz kompletna - nowa zacznij w innym katalogu")
        return
    if done == 0:
        if not prepare(a, r, rec, log):
            return
    else:
        p = r.pose()
        print(f"zrobione {done} z {len(TARGETS)}; robot mysli, ze stoi w ({p['x_mm']:.0f}, {p['y_mm']:.0f})")
        if input("Zgadza sie? Enter = jade dalej, q = koniec ").strip() == "q":
            return

    cams = 0.0
    for nr in range(done + 1, len(TARGETS) + 1):
        x, y, tape = TARGETS[nr - 1]
        if time.monotonic() - cams > 900:
            r.cmd("cams", "3600")
            cams = time.monotonic()
        print(f"cel {nr}/{len(TARGETS)}: ({x}, {y})")
        while True:
            t0 = time.monotonic()
            ok = goto(r, f"{x} {y}", a.timeout)
            if ok or r.at.get("pilot", 0) > t0:
                break
            if input("  Enter = ponow, q = koniec ").strip() == "q":
                return
        took = time.monotonic() - t0
        p = arrival(r)
        row = {"time": datetime.now(timezone.utc).isoformat(timespec="seconds"), "run": n, "nr": nr,
               "goal_x": x, "goal_y": y, "result": "done" if ok else "failed",
               "fail": "" if ok else r.last["pilot"].get("fail", ""), "time_s": round(took),
               "avoids": r.avoids, "robot_x": p["x_mm"], "robot_y": p["y_mm"],
               "robot_mm": round(math.hypot(p["x_mm"] - x, p["y_mm"] - y))}
        print(f"  {row['result']} po {took:.0f} s, wg robota {row['robot_mm']} mm od celu")
        if ok and tape:
            tx, ty = ask_xy()
            row.update(tape_x=tx, tape_y=ty, tape_mm=round(math.hypot(tx - x, ty - y)),
                       pose_err_mm=round(math.hypot(p["x_mm"] - tx, p["y_mm"] - ty)))
            print(f"  wg tasmy {row['tape_mm']} mm od celu, blad pozycji {row['pose_err_mm']} mm")
        append(os.path.join(a.session, CSV), row, FIELDS)
        if nr < len(TARGETS):
            if not ok and input("  Enter = nastepny cel, q = koniec ").strip() == "q":
                return
            if ok and tape:
                input("  Odsun sie. Enter = jade dalej ")


def main():
    p = parser(__doc__)
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
    a = p.parse_args()
    if not a.raport:
        session(a, run, CSV)
    report(a)


if __name__ == "__main__":
    main()
