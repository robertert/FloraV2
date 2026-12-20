#!/usr/bin/env python3
"""
Znaczniki czasu w trakcie testu -> <sesja>/marks.csv.

Dziala na laptopie przy robocie. Enter zapisuje chwile (UTC) z etykieta:
  - pusta linia: kolejny numer punktu (p1, p2, ...),
  - tekst: wlasna etykieta (np. "start", "pudlo lewo", "p3 powtorka"),
  - "u": usun ostatni znacznik,
  - "q" albo Ctrl+D: koniec.

Skrypty analizy (pose_errors.py, goto_stats.py, ...) lacza znaczniki
z truth.csv po etykiecie i wycinaja telemetrie wokol tych chwil.
Plik jest dopisywany, wiec przerwana sesje mozna kontynuowac.

Opcjonalnie --mqtt publikuje znacznik na flora/<robot>/note (retain off),
np. dla podgladu w MQTT Explorer. Do bazy nie trafia (Telegraf czyta
tylko tele/ i head/) - zrodlem prawdy jest marks.csv.

  tools/analysis/mark.py testy/2026-12-16-plansza-poza
"""
import argparse
import csv
import os
import subprocess
import sys
from datetime import datetime, timezone

from mqttargs import add_broker_args, broker_args


def load(path):
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def save(path, rows):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["time", "label", "note"])
        w.writeheader()
        w.writerows(rows)


def main():
    p = argparse.ArgumentParser(description=__doc__, add_help=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--help", action="help")
    p.add_argument("session", help="katalog sesji (tworzony, jesli nie ma)")
    p.add_argument("--mqtt", action="store_true", help="publikuj tez na flora/<robot>/note")
    add_broker_args(p)
    a = p.parse_args()

    os.makedirs(a.session, exist_ok=True)
    path = os.path.join(a.session, "marks.csv")
    rows = load(path)
    n = sum(1 for r in rows if r["label"].startswith("p") and r["label"][1:].isdigit())
    print(f"{path}: {len(rows)} znacznikow. Enter = p{n + 1}, tekst = etykieta, u = cofnij, q = koniec")

    while True:
        try:
            line = input("> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break
        if line == "q":
            break
        if line == "u":
            if rows:
                gone = rows.pop()
                if gone["label"] == f"p{n}":
                    n -= 1      # kolejny Enter da znowu ten numer
                print(f"usuniety: {gone['label']} {gone['time']}")
                save(path, rows)
            continue
        now = datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")
        if line:
            label, _, note = line.partition(" ")
        else:
            n += 1
            label, note = f"p{n}", ""
        rows.append({"time": now, "label": label, "note": note})
        save(path, rows)
        print(f"  {now}  {label} {note}")
        if a.mqtt:
            subprocess.run(["mosquitto_pub", *broker_args(a), "-t", f"flora/{a.robot}/note",
                            "-m", f"{label} {note}".strip()], timeout=10, check=False)
    print(f"zapisano {len(rows)} znacznikow w {path}")


if __name__ == "__main__":
    sys.exit(main())
