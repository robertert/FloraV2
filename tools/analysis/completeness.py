#!/usr/bin/env python3
"""
P-01, T-04: czy w bazie sa wszystkie pomiary z podanego okresu.

Bez lacznosci bryla zapisuje kazdy pomiar co 60 s i dosyla po polaczeniu, wiec
oczekiwany jest co najmniej jeden pomiar na minute. Dluzsza przerwa to brak.
Przerwy przy wylaczonym zasilaniu (po nich start `power_on`) sa wypisane osobno
i nie licza sie do procentu, bo robot wtedy nie mierzyl.

  export GRAFANA_URL=... GRAFANA_TOKEN_FLORA=...
  tools/analysis/completeness.py 2026-12-27T11:00:00Z 2026-12-27T12:00:00Z [katalog]

Czasy w UTC. Kod wyjscia 0 = mniej niz 1% brakow w kazdym pomiarze i zaden
restart z bledem. Z katalogiem sesji zapisuje tez completeness.csv.
"""
import csv
import os
import sys
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "telemetry"))
from export_run import query  # noqa: E402

TOPICS = ["power", "soil", "temp", "water", "pose", "weather", "sun"]    # lista z hub_spool.c
PERIOD = 60
STEP = 10               # rozdzielczosc zapytania, s
LIMIT = 1.0             # %
CLEAN = ("power_on", "software", "deepsleep", "deep_sleep")


def rows(flux):
    res = query(os.environ["GRAFANA_URL"], os.environ["GRAFANA_TOKEN_FLORA"], flux)["results"]["A"]
    if res.get("error"):
        sys.exit("blad zapytania: " + res["error"])
    out = []
    for fr in res.get("frames", []):
        # Grafana przy dwoch kolumnach zmienia nazwe _time na Time.
        names = ["_time" if f["name"] == "Time" else f["name"] for f in fr["schema"]["fields"]]
        out += [dict(zip(names, v)) for v in zip(*fr["data"]["values"])]
    return out


def times(name, start, stop):
    return sorted({r["_time"] / 1000 for r in rows(
        f'from(bucket:"flora") |> range(start:{start}, stop:{stop}) '
        f'|> filter(fn:(r)=>r._measurement=="{name}") '
        f'|> aggregateWindow(every:{STEP}s, fn:count, timeSrc:"_start", createEmpty:false) '
        f'|> group() |> keep(columns:["_time","_value"]) |> sort(columns:["_time"])')})


def boots(start, stop):
    """Prawdziwe starty: tele/boot idzie po KAZDYM polaczeniu, nowy start ma nowy numer."""
    out, last = [], {}
    for r in rows(
        f'from(bucket:"flora") |> range(start:{start}, stop:{stop}) '
        f'|> filter(fn:(r)=>r._measurement=="boot" and (r._field=="reset" or r._field=="boots")) '
        f'|> pivot(rowKey:["_time","source"], columnKey:["_field"], valueColumn:"_value") '
        f'|> group() |> sort(columns:["_time"])'):
        src, nr = r.get("source"), r.get("boots")
        if last.get(src) != nr:
            out.append((r["_time"] / 1000, src, r.get("reset") or "?"))
        last[src] = nr
    return out


def hms(t):
    return datetime.fromtimestamp(t, timezone.utc).strftime("%d.%m %H:%M:%S")


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    start, stop = sys.argv[1:3]
    t0, t1 = (datetime.fromisoformat(s.replace("Z", "+00:00")).timestamp() for s in (start, stop))
    if t1 > datetime.now(timezone.utc).timestamp():
        sys.exit("koniec okresu jest w przyszlosci")
    with ThreadPoolExecutor(4) as pool:
        starts = pool.submit(boots, start, stop)
        data = dict(zip(TOPICS, pool.map(lambda n: times(n, start, stop), TOPICS)))
    starts = starts.result()
    off = [t for t, src, why in starts if src == "tele" and why == "power_on"]
    ok, table = True, []
    print(f"{start} - {stop}, {(t1 - t0) / 3600:.2f} h, oczekiwany pomiar co {PERIOD} s\n")
    print(f"{'pomiar':9}{'brakow':>8}{'%':>8}{'najdluzsza':>12}")
    for name, t in data.items():
        edges = [t0, *t, t1]
        lost = longest = 0
        powered = t1 - t0
        gaps = []
        for a, b in zip(edges, edges[1:]):
            miss = max(0, round((b - a) / PERIOD) - 1)
            if not miss:
                longest = max(longest, b - a)
                continue
            # start publikowany jest dopiero po polaczeniu, bywa ponad minute pozniej
            back = [s for s in off if a <= s <= b + 2 * PERIOD]
            no_power = bool(back)
            # Po starcie pomiar ma wrocic. Gdy nie wraca (np. zepsuty czujnik), to juz brak.
            if back and b - back[-1] > 2 * PERIOD:
                gaps.append((a, back[-1], True))
                powered -= back[-1] - a
                a, no_power = back[-1], False
                miss = round((b - a) / PERIOD) - 1
            gaps.append((a, b, no_power))
            if no_power:
                powered -= b - a
            else:
                lost += miss
                longest = max(longest, b - a)
        pct = 100.0 * lost * PERIOD / powered if powered > 0 else 100.0
        ok &= pct < LIMIT
        table.append(dict(measurement=name, lost=lost, percent=round(pct, 2), longest_s=round(longest)))
        print(f"{name:9}{lost:8}{pct:8.2f}{longest:10.0f} s" + ("" if t else "   BRAK DANYCH"))
        if t:
            for a, b, no_power in gaps[:8]:
                print(f"    {hms(a)} - {hms(b)}, {b - a:.0f} s" + (", wylaczone zasilanie" if no_power else ""))
            if len(gaps) > 8:
                print(f"    ... i {len(gaps) - 8} dalszych")
    bad = [s for s in starts if s[2] not in CLEAN]
    print(f"\nstarty: {len(starts)}, z bledem: {len(bad)}")
    for t, src, why in starts[:20]:
        print(f"  {hms(t)} {'bryla' if src == 'tele' else src}: {why}")
    ok &= not bad
    print("\n" + ("SPELNIONE" if ok else "NIESPELNIONE") + f" (braki < {LIMIT:.0f}% i zero startow z bledem)")
    if len(sys.argv) > 3:
        os.makedirs(sys.argv[3], exist_ok=True)
        path = os.path.join(sys.argv[3], "completeness.csv")
        with open(path, "w", newline="") as f:
            w = csv.DictWriter(f, table[0].keys())
            w.writeheader()
            w.writerows(table)
        print("zapisano " + path)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
