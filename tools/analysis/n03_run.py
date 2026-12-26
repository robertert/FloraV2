#!/usr/bin/env python3
"""
N-03: robot zatrzymuje sie przed kartonem bez dotkniecia go. 7 prob przodem
(goto z (0, 0) w strone (1500, 0)) i 3 tylem (jazda reczna z (900, 0)).

Na czas testu wylacza objazdy (p_avoid_n 0), zeby robot stal przed kartonem,
a nie omijal go przed pomiarem; na koncu przywraca poprzednia wartosc.

  tools/analysis/n03_run.py testy/2026-12-26-n03 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem
  tools/analysis/n03_run.py testy/2026-12-26-n03 --raport     # samo podsumowanie

Postoj dalej niz FAR od kartonu to falszywy alarm: zostaje w tabeli, ale probe
sie powtarza. Dotkniecie kartonu albo brak zatrzymania = proba nieudana, bez
powtorki. Przerwany test mozna dokonczyc ta sama komenda.
"""
import csv
import math
import os
import signal
import subprocess
import time
from datetime import datetime, timezone

from n01_run import Robot, append, goto, parser, prepare, session
from mqttargs import broker_args

TRIALS = [
    ("przod", "przednia sciana kartonu na x = 1500, srodek na linii jazdy (y = 0)"),
    ("przod", "x = 1500, srodek na linii, karton obrocony o 45 stopni"),
    ("przod", "x = 1500, karton przesuniety 15 cm w lewo"),
    ("przod", "x = 1500, karton przesuniety 15 cm w prawo"),
    ("przod", "x = 1200, srodek na linii"),
    ("przod", "x = 1500, karton przesuniety 25 cm w lewo"),
    ("przod", "x = 1500, karton przesuniety 25 cm w prawo"),
    ("tyl", "za robotem, 90 cm od jego tylnej sciany, na srodku"),
    ("tyl", "za robotem, 90 cm, przesuniety 10 cm w bok"),
    ("tyl", "za robotem, 90 cm, na srodku, obrocony o 45 stopni"),
]
FAR = {"przod": 600, "tyl": 500}    # mm; progi straznika to 350 i 300
BACK_MAX_MM = 750                   # tylem najdalej tyle, czyli 15 cm przed karton
BACK_POWER = 50                     # % pid_vmax
FIELDS = ["time", "run", "nr", "side", "setup", "result", "tape_mm", "contact",
          "guard_mm", "reasons", "robot_x", "robot_y", "drive_mm"]
CSV = "n03.csv"
VALID = ("ok", "KONTAKT", "NIE STANAL")


class GuardRobot(Robot):
    TOPICS = (*Robot.TOPICS, "tele/safety", "config_pilot")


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
    valid = [x for x in rows if x["result"] in VALID]
    print(f"\nproby wazne: {len(valid)} z {len(TRIALS)}, "
          f"falszywe alarmy (powtorzone): {len(rows) - len(valid)}")
    for side in ("przod", "tyl"):
        v = [x for x in valid if x["side"] == side]
        d = [float(x["tape_mm"]) for x in v if x["result"] == "ok"]
        if v:
            print(f"{side}: zatrzymal sie bez kontaktu {len(d)} z {len(v)}"
                  + (f", odleglosc {min(d):.0f}-{max(d):.0f} mm, srednio {sum(d) / len(d):.0f}" if d else ""))
    for x in valid:
        if x["result"] != "ok":
            print(f"  proba {x['nr']} ({x['setup']}): {x['result']}")


def set_avoid(r, value):
    r.last.pop("config_pilot", None)
    r.cmd("config/p_avoid_n", f"{value:g}")
    t0 = time.monotonic()
    while time.monotonic() - t0 < 30:
        time.sleep(0.2)
        if r.last.get("config_pilot", {}).get("p_avoid_n") == value:
            return True
    return False


def back_up(a, r):
    """Tylem az do zatrzymania przez straznika; True = stanal sam."""
    p0, t0, still = r.pose(), time.monotonic(), None
    r.cmd("drive_power", str(BACK_POWER))
    # Jedno stale polaczenie: komenda co 0,3 s, a bez niej bryla sama staje.
    pub = subprocess.Popen(["mosquitto_pub", *broker_args(a), "-t", r.base + "cmd/drive", "-l"],
                           stdin=subprocess.PIPE, text=True, bufsize=1, start_new_session=True)
    try:
        while time.monotonic() - t0 < 25:
            pub.stdin.write("back\n")
            time.sleep(0.3)
            if not r.fresh() or time.monotonic() - r.at.get("safety", -99) > 3:
                print("  brak swiezych danych z robota - stop")
                return False
            p = r.last["pose"]
            if math.hypot(p["x_mm"] - p0["x_mm"], p["y_mm"] - p0["y_mm"]) > BACK_MAX_MM:
                print(f"  przejechal {BACK_MAX_MM} mm i nie stanal - stop")
                return False
            if r.last["safety"]["rev"]:
                still = None
            elif still is None:
                still = time.monotonic()
            elif time.monotonic() - still > 1.5:
                return True
        print("  nie dojechal w 25 s - stop")
        return False
    finally:
        try:
            pub.stdin.write("stop\n")
            pub.stdin.close()
            pub.wait(5)
        except (OSError, subprocess.TimeoutExpired):
            pub.kill()
        r.cmd("drive", "stop", tries=4)


def place(a, r, target):
    """Dojazd na miejsce startu proby; objazdy sa wylaczone, wiec ponawiamy."""
    while True:
        for _ in range(3):
            if goto(r, target, a.timeout):
                return True
        if input("  nie dojechal na start. Enter = ponow, q = koniec ").strip() == "q":
            return False


def ask(text, side):
    """(odleglosc mm, kontakt)"""
    while True:
        s = input(text).strip().lower()
        if s == "k":
            return 0.0, True
        try:
            return float(s.replace(",", ".")), False
        except ValueError:
            print("  wpisz liczbe w mm albo k")


def trials(a, r, n):
    done = {int(x["nr"]) for x in load(a) if x["result"] in VALID}
    at = "przod"        # po prepare robot stoi na (0, 0)
    fresh_start = True
    for nr, (side, setup) in enumerate(TRIALS, 1):
        while nr not in done:
            print(f"\nproba {nr}/{len(TRIALS)}, {side}")
            if not fresh_start or side != at:
                input("  Zabierz karton z drogi i odsun sie. Enter = robot jedzie na start ")
                if not place(a, r, "0 0 0" if side == "przod" else "900 0 0"):
                    return
            at, fresh_start = side, False
            if input(f"  Postaw karton: {setup}.\n  Odsun sie, wlacz film. "
                     "Enter = jazda, q = koniec ").strip() == "q":
                return
            p0 = r.pose()
            if side == "przod":
                t0 = time.monotonic()
                reached = goto(r, "1500 0", 60)
                if not reached and r.at.get("pilot", 0) <= t0:
                    continue            # komenda nie doszla, to nie jest proba
                stopped = not reached
                r.cmd("goto", "stop")
            else:
                stopped = back_up(a, r)
            g = dict(r.last.get("safety", {}))
            time.sleep(1.5)
            p = r.pose()
            d, contact = ask("  TASMA: od najdalej wysunietego punktu robota do kartonu [mm], "
                             "k = dotknal kartonu > ", side)
            result = ("KONTAKT" if contact else "NIE STANAL" if not stopped else
                      "falszywy alarm" if d > FAR[side] else "ok")
            append(os.path.join(a.session, CSV), {
                "time": datetime.now(timezone.utc).isoformat(timespec="seconds"), "run": n, "nr": nr,
                "side": side, "setup": setup, "result": result, "tape_mm": d, "contact": int(contact),
                "guard_mm": g.get("front_mm" if side == "przod" else "rear_mm"), "reasons": g.get("reasons"),
                "robot_x": p["x_mm"], "robot_y": p["y_mm"],
                "drive_mm": round(math.hypot(p["x_mm"] - p0["x_mm"], p["y_mm"] - p0["y_mm"]))}, FIELDS)
            print(f"  wynik: {result}")
            if result in VALID:
                break
            print("  za daleko od kartonu, powtarzam te probe")


def run(a, r, n, rec, log):
    t0 = time.monotonic()
    while not ("config_pilot" in r.last and "safety" in r.last) and time.monotonic() - t0 < 15:
        time.sleep(0.2)
    old = r.last.get("config_pilot", {}).get("p_avoid_n")
    if old is None:
        raise RuntimeError("robot nie podal ustawien pilota (config_pilot), nic nie zmieniam")
    if not r.last.get("safety", {}).get("en"):
        raise RuntimeError("straznik jest wylaczony albo milczy - wlacz: cmd/config/guard_en 1")
    if old == 0:
        print("UWAGA: p_avoid_n jest juz 0 (moze po przerwanym tescie). Zwykle bylo 8.")
        s = input("Ile przywrocic po tescie? [8] ").strip()
        old = int(s) if s.isdigit() and int(s) <= 10 else 8
    try:
        if not set_avoid(r, 0):
            raise RuntimeError("robot nie potwierdzil wylaczenia objazdow")
        if prepare(a, r, rec, log):
            trials(a, r, n)
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        try:
            r.cmd("goto", "stop", tries=4)
            back = set_avoid(r, old)
        except (subprocess.SubprocessError, OSError):
            back = False
        print(f"objazdy przywrocone: p_avoid_n {old:g}" if back else
              f"NIE POTWIERDZONO - wyslij z panelu: cmd/config/p_avoid_n {old:g}")


def main():
    p = parser(__doc__)
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
    a = p.parse_args()
    if not a.raport:
        session(a, run, CSV, GuardRobot)
    report(a)


if __name__ == "__main__":
    main()
