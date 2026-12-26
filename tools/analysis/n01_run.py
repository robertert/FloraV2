#!/usr/bin/env python3
"""
Przejazd N-01 (dokladnosc pozycji): okrazenia po prostokacie bez resetu pomiedzy.

Skrypt wlacza nagranie, zeruje poze, wysyla kolejne cele i czeka na dojazd.
Po kazdym okrazeniu prosi o wynik z tasmy i dopisuje go razem z poza robota
do <sesja>/n01.csv. Robot rusza dalej dopiero po podaniu wyniku.

  tools/analysis/n01_run.py testy/2026-12-25-n02 --laps 3 \\
      -h <domena> -p 8883 -u panel --cafile /etc/ssl/cert.pem

O haslo zapyta sam (albo -P). Ctrl+C = stop robota i koniec.
Poza robota: "dojazd" = chwila done, "10s" = po 10 s postoju (palik w kadrze).
"""
import argparse
import csv
import getpass
import json
import math
import os
import signal
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone

from mqttargs import add_broker_args, broker_args

ROUTE = [("1000 0", 0), ("1000 1500", 0), ("200 1500 0", 30), ("0 0 0", 30)]   # x 200: przy 0 stoi lozko
LAP_M = 4.8
BUSY = {"turn", "drive", "final", "scan"}
FIELDS = ["time", "run", "lap", "track_m", "tape_x", "tape_y", "tape_th",
          "arr_x", "arr_y", "arr_th", "arr_err_mm", "arr_err_deg",
          "r10_x", "r10_y", "r10_th", "r10_err_mm", "r10_err_deg", "n_tag"]


class Robot:
    TOPICS = ("tele/pose", "tele/pilot")

    def __init__(self, a):
        self.a, self.last, self.at, self.waiting = a, {}, {}, False
        self.avoids = 0     # najwiecej objazdow od ostatniego goto
        self.base = f"flora/{a.robot}/"
        self.sub = subprocess.Popen(
            ["mosquitto_sub", *broker_args(a), "-v",
             *(x for t in self.TOPICS for x in ("-t", self.base + t))],
            stdout=subprocess.PIPE, text=True, bufsize=1, start_new_session=True)
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.sub.stdout:
            topic, _, body = line.strip().partition(" ")
            self.on_message(topic[len(self.base):], body)
            try:
                key = topic.rsplit("/", 1)[-1]
                self.last[key] = json.loads(body)
                self.at[key] = time.monotonic()
                if key == "pilot":      # pilot zeruje licznik jeszcze przed "done"
                    self.avoids = max(self.avoids, int(self.last[key].get("avoids", 0)))
            except ValueError:
                pass

    def on_message(self, topic, body):
        """Dla testow, ktore potrzebuja wiecej niz ostatniej pozy."""

    def cmd(self, name, value, tries=10):
        """Kazda komende mozna bezpiecznie powtorzyc, wiec przy zlym laczu ponawiamy."""
        for left in range(tries - 1, -1, -1):
            try:
                subprocess.run(["mosquitto_pub", *broker_args(self.a),
                                "-t", self.base + "cmd/" + name, "-m", value],
                               check=True, timeout=10, stderr=subprocess.DEVNULL)
                return
            except subprocess.SubprocessError:
                if left == 0:
                    raise
                print(f"  broker nie odpowiada, ponawiam {name} ({left})")
                time.sleep(2)

    def fresh(self):
        return time.monotonic() - self.at.get("pose", -99) < 3

    def pose(self, wait_s=180):
        """Swieza poza; zerwane lacze przeczekujemy (robot laczy sie sam)."""
        t0 = time.monotonic()
        while not self.fresh():
            if time.monotonic() - t0 > wait_s:
                raise RuntimeError(f"od {wait_s} s brak pozycji z robota (tele/pose)")
            if time.monotonic() - t0 > 2 and not self.waiting:
                self.waiting = True
                print("  brak danych z robota (lacze robota albo laptopa) - czekam")
            time.sleep(0.2)
        if self.waiting:
            self.waiting = False
            print(f"  dane wrocily po {time.monotonic() - t0:.0f} s")
        return dict(self.last["pose"])

    def state(self, since):
        """Stan pilota z wiadomosci nowszej niz `since`, inaczej None."""
        return self.last["pilot"]["state"] if self.at.get("pilot", 0) > since else None


def goto(r, target, timeout_s):
    """True = dojechal. Wynik uznajemy dopiero, gdy pilot najpierw ruszyl."""
    t0 = time.monotonic()
    r.avoids = 0
    r.cmd("goto", target)
    moving, start_by = False, t0 + 8
    while time.monotonic() - t0 < timeout_s:
        time.sleep(0.1)
        s = r.state(t0)
        if s in BUSY and time.monotonic() - r.at["pilot"] <= 5:
            moving = True
        elif moving and s in BUSY:
            # Pilot milczy: zerwane lacze albo przepadlo "done" (qos 0). Robot
            # jedzie dalej sam, wiec po powrocie lacza dajemy pilotowi 3 s
            # na odezwanie sie, a potem rozstrzyga pozycja.
            seen = r.at["pilot"]
            r.pose()
            time.sleep(3)
            if r.at["pilot"] > seen:
                continue
            p, (x, y) = r.pose(), [float(v) for v in target.split()[:2]]
            d = math.hypot(p["x_mm"] - x, p["y_mm"] - y)
            print(f"  brak wiadomosci o koncu jazdy, robot {d:.0f} mm od celu")
            return d < 100
        elif moving and s == "done":
            return True
        elif moving and s is not None:
            print(f"  pilot: {s}, powod: {r.last['pilot'].get('fail')}")
            return False
        elif not moving and not r.fresh():
            r.pose()                # przeczekaj zerwane lacze i daj robotowi sie odezwac
            start_by = time.monotonic() + 8
        elif not moving and time.monotonic() > start_by:
            print("  robot nie ruszyl (straznik, obszar albo pilot wylaczony - patrz log w panelu)")
            return False
    print("  za dlugo jedzie - zatrzymuje")
    r.cmd("goto", "stop")
    return False


def ask_tape():
    while True:
        s = input("  TASMA: x y kat (mm, stopnie; w lewo +, w prawo -), np. 30 -30 3 > ")
        try:
            x, y, th = (float(v) for v in s.replace(",", " ").split())
            return x, y, th
        except ValueError:
            print("  potrzebne sa trzy liczby")


def err(p, tape):
    d = (p["th_deg"] - tape[2] + 180) % 360 - 180
    return math.hypot(p["x_mm"] - tape[0], p["y_mm"] - tape[1]), abs(d)


def append(path, row, fields=FIELDS):
    new = not os.path.exists(path)
    with open(path, "a", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        if new:
            w.writeheader()
        w.writerow(row)


def free_name(session):
    n = 1
    while os.path.exists(os.path.join(session, f"{n}.log")):
        n += 1
    return n


def prepare(a, r, rec, log):
    """Reset pozy na (0, 0) i sprawdzenie palika oraz nagrania; False = koniec."""
    r.cmd("cams", "3600")
    input("Robot srodkiem osi na (0, 0), przodem do palika 2. Enter = reset pozycji ")
    r.cmd("pose_reset", "0 0 0")
    time.sleep(3)
    tag0 = r.pose()["n_tag"]
    print("  30 s na zlapanie palika...")
    time.sleep(a.settle)
    p = r.pose()
    print(f"  start: x {p['x_mm']:.0f}, y {p['y_mm']:.0f}, kat {p['th_deg']:.1f}, "
          f"odczytow palika {p['n_tag'] - tag0}")
    # record.py pisze przez bufor, wiec plik rosnie dopiero po kilku sekundach.
    if rec.poll() is None and os.path.exists(log) and os.path.getsize(log) > 0:
        print(f"  nagranie dziala: {log}")
    else:
        print("  UWAGA: nagranie nie dziala - q, zeby zaczac od nowa")
    if p["n_tag"] == tag0:
        print("  UWAGA: robot nie widzi palika")
    if math.hypot(p["x_mm"], p["y_mm"]) > 30:
        print("  UWAGA: ponad 3 cm od zera - lepiej poprawic ustawienie i zaczac od nowa")
    return input("Enter = jazda, q = koniec ").strip() != "q"


def arrival(r):
    """Poza z konca jazdy: koncowy komunikat pilota niesie ja z chwili
    zatrzymania, a tele/pose moze byc starsza."""
    if r.last["pilot"]["state"] == "done":
        return dict(r.last["pilot"])
    time.sleep(1.5)
    return r.pose()


def run(a, r, n, rec, log):
    if not prepare(a, r, rec, log):
        return
    for lap in range(1, a.laps + 1):
        for target, wait in ROUTE:
            print(f"okrazenie {lap}/{a.laps}: cel {target}")
            while not goto(r, target, a.timeout):
                if input("  Enter = ponow ten cel, q = koniec ").strip() == "q":
                    return
            arr = arrival(r)
            if wait:
                time.sleep(min(10, a.settle))
                p10 = r.pose()
                time.sleep(max(0, min(wait, a.settle) - 10))
        tape = ask_tape()
        e0, e1 = err(arr, tape), err(p10, tape)
        append(os.path.join(a.session, "n01.csv"), dict(zip(FIELDS, [
            datetime.now(timezone.utc).isoformat(timespec="seconds"), n, lap, round(LAP_M * lap, 1), *tape,
            arr["x_mm"], arr["y_mm"], arr["th_deg"], round(e0[0]), round(e0[1], 1),
            p10["x_mm"], p10["y_mm"], p10["th_deg"], round(e1[0]), round(e1[1], 1), p10["n_tag"]])))
        print(f"  blad: po dojezdzie {e0[0]:.0f} mm / {e0[1]:.1f} st, "
              f"po 10 s {e1[0]:.0f} mm / {e1[1]:.1f} st")
        if lap < a.laps:
            input("Odsun sie. Enter = nastepne okrazenie ")


def parser(doc):
    p = argparse.ArgumentParser(description=doc, add_help=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--help", action="help")
    p.add_argument("session")
    p.add_argument("--timeout", type=float, default=240, help="limit na jeden cel [s]")
    p.add_argument("--settle", type=float, default=30, help="postoj przy paliku [s]")
    add_broker_args(p)
    return p


def session(a, run, result, robot=Robot):
    """Polaczenie, nagranie do <sesja>/<n>.log, run(a, r, n, rec, log), sprzatanie."""
    if a.user and not a.password:
        a.password = getpass.getpass("haslo MQTT: ")

    os.makedirs(a.session, exist_ok=True)
    n = free_name(a.session)
    log = os.path.join(a.session, f"{n}.log")
    r = robot(a)
    rec = None
    try:
        time.sleep(3)
        r.pose()
        r.cmd("rec", "off")     # wlaczone wczesniej = nagranie bez naglowka
        time.sleep(1)
        rec = subprocess.Popen(
            [sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../rec/record.py"),
             "--start", *broker_args(a), "--robot", a.robot, "-o", log],
            stdout=subprocess.DEVNULL, start_new_session=True)
        time.sleep(3)
        run(a, r, n, rec, log)
    except (KeyboardInterrupt, EOFError):
        print("\nprzerwane")
    except (RuntimeError, subprocess.SubprocessError) as e:
        # Bez tresci polecenia: zawiera haslo.
        print("blad:", e if isinstance(e, RuntimeError) else "nie udalo sie wyslac komendy do brokera")
    finally:
        # Drugie Ctrl+C nie moze przerwac sprzatania: zostawalo nagrywanie w tle.
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        try:
            r.cmd("goto", "stop", tries=4)
        except (subprocess.SubprocessError, OSError):
            print("NIE UDALO SIE WYSLAC STOP - zatrzymaj robota z panelu")
        if rec and rec.poll() is None:
            rec.send_signal(signal.SIGINT)
            try:
                rec.wait(20)
            except subprocess.TimeoutExpired:
                os.killpg(rec.pid, signal.SIGKILL)
        r.sub.terminate()
    print(f"koniec, wyniki: {os.path.join(a.session, result)}")


def main():
    p = parser(__doc__)
    p.add_argument("--laps", type=int, default=1)
    session(p.parse_args(), run, "n01.csv")


if __name__ == "__main__":
    main()
