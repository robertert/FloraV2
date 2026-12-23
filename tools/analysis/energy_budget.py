#!/usr/bin/env python3
"""
Sredni pobor pradu w trybach pracy (wymaganie E-01) z telemetrii INA226.

W katalogu sesji potrzebne: power.csv (export_run.py) i marks.csv (mark.py).
Znaczniki: nazwa trybu na poczatku odcinka, "stop" na koncu:
  postoj ... stop, jazda ... stop, podlewanie ... stop
Kazdy odcinek to jedno powtorzenie. Wynik to srednia ze srednich odcinkow,
a +- to odchylenie standardowe MIEDZY odcinkami (nie miedzy probkami:
sasiednie probki nie sa niezalezne i zanizylyby niepewnosc).

Uspienie: bryla spi i INA226 nie mierzy, wiec prad z multimetru podaje sie
recznie. Bryla budzi sie co --sleep-s na --awake-s; w tym czasie liczony
jest prad postoju.

  tools/analysis/energy_budget.py testy/2026-12-28-prad --sleep-ma 5.1
"""
import argparse
import csv
import os
import statistics as st
import sys
from datetime import datetime

MODES = ["postoj", "jazda", "podlewanie"]


def ts(s):
    return datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp()


def read(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def segments(marks):
    out, cur = [], None
    for m in sorted(marks, key=lambda m: ts(m["time"])):
        label = m["label"].lower()
        if label in MODES:
            if cur:
                sys.exit(f"brak 'stop' po '{cur[0]}' przed {m['time']}")
            cur = (label, ts(m["time"]))
        elif label == "stop" and cur:
            out.append((*cur, ts(m["time"])))
            cur = None
    if cur:
        sys.exit(f"ostatni odcinek '{cur[0]}' bez 'stop'")
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("session")
    p.add_argument("--sleep-ma", type=float, help="prad we snie z multimetru [mA]")
    p.add_argument("--sleep-s", type=float, default=1800, help="dlugosc snu [1800]")
    p.add_argument("--awake-s", type=float, default=95, help="czas na jawie po wybudzeniu [95]")
    p.add_argument("--volt", type=float, default=12.8, help="napiecie nominalne [12.8]")
    p.add_argument("--hours", default="9.3,14.4,0.2,0.1",
                   help="h/dobe: uspienie,postoj,jazda,podlewanie")
    a = p.parse_args()
    hours = dict(zip(["uspienie"] + MODES, map(float, a.hours.split(","))))
    if len(hours) != 4 or abs(sum(hours.values()) - 24) > 0.05:
        sys.exit("--hours: potrzebne 4 liczby o sumie 24")

    pw = [(ts(r["time"]), float(r["a"]) * 1000)
          for r in read(os.path.join(a.session, "power.csv")) if r.get("a")]
    runs = {m: [] for m in MODES}
    print("odcinek        czas   probek  srednia     max")
    for mode, t0, t1 in segments(read(os.path.join(a.session, "marks.csv"))):
        x = [i for t, i in pw if t0 <= t <= t1]
        if len(x) < 5:
            print(f"{mode:12s} {t1 - t0:5.0f} s  {len(x):5d}   za malo probek, pomijam")
            continue
        runs[mode].append(st.mean(x))
        print(f"{mode:12s} {t1 - t0:5.0f} s  {len(x):5d}  {st.mean(x):6.1f}  {max(x):7.1f} mA")

    mean = {m: st.mean(v) for m, v in runs.items() if v}
    sd = {m: st.stdev(v) for m, v in runs.items() if len(v) > 1}
    if a.sleep_ma is not None and "postoj" in mean:
        mean["uspienie"] = ((a.sleep_ma * a.sleep_s + mean["postoj"] * a.awake_s)
                            / (a.sleep_s + a.awake_s))

    print(f"\n{'tryb':12s} {'I [mA]':>8s} {'+-':>6s}  n  {'h/dobe':>6s}  Wh/dobe")
    total = 0.0
    for m in ["uspienie"] + MODES:
        if m not in mean:
            print(f"{m:12s}  brak danych")
            total = None
            continue
        wh = mean[m] / 1000 * a.volt * hours[m]
        if total is not None:
            total += wh
        s = f"{sd[m]:6.1f}" if m in sd else "     -"
        print(f"{m:12s} {mean[m]:8.1f} {s}  {len(runs.get(m, [])) or '-'}  {hours[m]:6.1f}  {wh:7.2f}")
    if a.sleep_ma is not None and "uspienie" in mean:
        print(f"  (uspienie: sam sen {a.sleep_ma:g} mA, z wybudzeniami {mean['uspienie']:.1f} mA)")
    print("razem: " + (f"{total:.1f} Wh/dobe" if total is not None else "niepelne"))


if __name__ == "__main__":
    main()
