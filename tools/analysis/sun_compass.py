#!/usr/bin/env python3
"""
F-01: strona, z ktorej swieci slonce, i odroznienie slonca od cienia (krzyz VEML).

Kierunek: 8 ustawien co 45 st w pelnym sloncu, porownanie z NOAA, limit 45 st. Robot
startuje rownolegle do sciany i sam sie obraca. Kat obrotu pochodzi z zyroskopu
(tele/pose_gyro_tags): ten wariant nie uzywa slonca ani kompasu, wiec pomiar nie
sprawdza sam siebie. Na koncu wraca do kierunku startu, a Ty oceniasz przy scianie,
o ile sie pomylil. --recznie = obracasz go sam, wedlug linii na podlodze.
Cien: --cien = 3 pomiary bez jazdy, kopula zaslonieta od slonca.

  tools/analysis/sun_compass.py testy/2026-12-31-f01 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem [--cien]
  tools/analysis/sun_compass.py testy/2026-12-31-f01 --raport --seria 2 --sciana 172.5

--sciana = azymut geograficzny (CW od polnocy), w ktory patrzy przod robota
w ustawieniu 1. Odczytac z mapy (geoportal). Bez niego raport pokazuje tylko rozrzut
miedzy ustawieniami, a to nie wystarcza do zaliczenia F-01.
"""
import csv
import getpass
import json
import math
import os
import statistics
import subprocess
import time
from datetime import datetime, timezone

from n01_run import BUSY, Robot, append, parser

FIELDS = ["time", "run", "nr", "turn_deg", "sun_az", "sun_el", "meas_az", "meas_std",
          "n", "n_invalid", "lux_max", "lux_0", "lux_1", "lux_2", "lux_3", "gate", "pose_th"]
END_FIELDS = ["time", "run", "gyro_deg", "wall_deg"]
CSV = "f01.csv"
END_CSV = "f01_koniec.csv"     # powrot do kierunku startu: zyroskop i sciana
GYRO = "pose_gyro_tags"
MIN_LUX = 15000     # prog robota: ponizej nie uznaje swiatla za slonce
LIMIT = 45          # wskazana ma byc strona, z ktorej swieci slonce
CONTRAST = 0.55     # jak contrast_min w flora_seek.h; do tego MIN_LUX jak direct_lux
SHADE_CSV = "f01_cien.csv"
SHADE_FIELDS = ["time", "nr", "contrast", "lux_max", "lux_0", "lux_1", "lux_2", "lux_3"]


def wrap(d):
    return (d + 180) % 360 - 180


def contrast(lux):          # jak flora_seek_contrast()
    return (max(lux) - min(lux)) / (max(lux) + min(lux)) if max(lux) > 0 else 0.0


def direct(lux):            # jak is_direct() w flora_seek.c
    return contrast(lux) >= CONTRAST and max(lux) >= MIN_LUX


def luxes(x):
    return [float(x[f"lux_{i}"]) for i in range(4)]


def cmean(v):
    return math.degrees(math.atan2(sum(math.sin(math.radians(x)) for x in v),
                                   sum(math.cos(math.radians(x)) for x in v)))


def sun_position(t, lat, lon):
    """(azymut CW od polnocy, wysokosc) wedlug NOAA Solar Calculator."""
    r, d = math.radians, math.degrees
    c = (t / 86400 + 2440587.5 - 2451545) / 36525
    l0 = (280.46646 + c * (36000.76983 + 0.0003032 * c)) % 360
    m = 357.52911 + c * (35999.05029 - 0.0001537 * c)
    e = 0.016708634 - c * (0.000042037 + 0.0000001267 * c)
    eq = (math.sin(r(m)) * (1.914602 - c * (0.004817 + 0.000014 * c))
          + math.sin(r(2 * m)) * (0.019993 - 0.000101 * c) + math.sin(r(3 * m)) * 0.000289)
    om = 125.04 - 1934.136 * c
    lam = l0 + eq - 0.00569 - 0.00478 * math.sin(r(om))
    eps = 23 + (26 + (21.448 - c * (46.815 + c * (0.00059 - 0.001813 * c))) / 60) / 60 + 0.00256 * math.cos(r(om))
    dec = math.asin(math.sin(r(eps)) * math.sin(r(lam)))
    y = math.tan(r(eps / 2)) ** 2
    eot = 4 * d(y * math.sin(2 * r(l0)) - 2 * e * math.sin(r(m))
                + 4 * e * y * math.sin(r(m)) * math.cos(2 * r(l0))
                - 0.5 * y * y * math.sin(4 * r(l0)) - 1.25 * e * e * math.sin(2 * r(m)))
    ha = r(((t % 86400) / 60 + eot + 4 * lon) / 4 - 180)
    la = r(lat)
    el = math.asin(math.sin(la) * math.sin(dec) + math.cos(la) * math.cos(dec) * math.cos(ha))
    az = math.atan2(-math.cos(dec) * math.sin(ha),
                    math.sin(dec) * math.cos(la) - math.cos(dec) * math.sin(la) * math.cos(ha))
    return d(az) % 360, d(el)


class SunRobot(Robot):
    TOPICS = ("tele/pose", "tele/pilot", "tele/" + GYRO, "head/sun", "tele/nav_sun", "config_nav")

    def __init__(self, a):
        self.samples, self.site = [], None
        super().__init__(a)

    def on_message(self, topic, body):
        try:
            m = json.loads(body)
        except ValueError:
            return
        if topic == "head/sun":
            self.samples.append((time.monotonic(), m))
        elif topic == "config_nav" and "site_lat" in m:
            self.site = m


def gyro(r):
    """(kat z zyroskopu, liczba poprawek z palikow), swieze."""
    t0 = time.monotonic()
    while time.monotonic() - r.at.get(GYRO, -99) > 2:
        if time.monotonic() - t0 > 60:
            raise RuntimeError("od 60 s brak kata z robota (tele/pose_gyro_tags)")
        time.sleep(0.1)
    p = r.last[GYRO]
    return p["th_deg"], p["n_tag"]


def turn_to(r, right_deg, g0, timeout_s=60):
    """Obrot do `right_deg` w prawo od kata zyroskopu g0. Pilot liczy kat po swojemu
    (z kompasem i sloncem), wiec cel przeliczamy na jego uklad tuz przed obrotem."""
    for _ in range(3):
        left = wrap(g0 - right_deg - gyro(r)[0])
        if abs(left) <= 5:
            return True
        t0 = time.monotonic()
        r.cmd("turn", f"{wrap(r.pose()['th_deg'] + left):.1f}")
        moving = False
        while time.monotonic() - t0 < timeout_s:
            time.sleep(0.1)
            st = r.state(t0)
            if st in BUSY:
                moving = True
            elif moving and st == "failed":
                print(f"  pilot przerwal obrot: {r.last['pilot'].get('fail')}")
                return False
            elif moving and st is not None:
                break
            elif not moving and time.monotonic() - t0 > 8:
                print("  robot nie ruszyl (straznik albo pilot wylaczony - patrz log w panelu)")
                return False
        else:
            r.cmd("goto", "stop")
            print("  za dlugo sie obraca - zatrzymany")
            return False
        time.sleep(2)
    return abs(wrap(g0 - right_deg - gyro(r)[0])) <= 10


def light(r, max_age=4):
    s = r.samples[-1:]
    return max(s[0][1]["lux"]) if s and time.monotonic() - s[0][0] < max_age else None


def measure(r, seconds, min_lux):
    """Pomiary z `seconds` sekund albo None, gdy zabraklo danych lub slonca."""
    t0 = time.monotonic()
    r.samples = []
    while time.monotonic() - t0 < seconds:
        time.sleep(1)
        lx = light(r)
        print(f"\r  {seconds - (time.monotonic() - t0):4.0f} s, "
              + (f"najjasniejszy czujnik {lx:6.0f} lx " if lx is not None else "BRAK DANYCH z glowicy     "),
              end="", flush=True)
    print()
    v = [m for _, m in r.samples]
    if len(v) < seconds / 4:
        print(f"  za malo pomiarow ({len(v)}) - lacze albo glowica")
        return None
    dim = sum(max(m["lux"]) < min_lux for m in v)
    if dim > len(v) / 10:
        print(f"  za ciemno w {dim} z {len(v)} pomiarow: kopula nie stala w pelnym sloncu")
        return None
    good = [m for m in v if m["valid"]]
    return (v, good) if len(good) >= len(v) / 2 else None


def run(a, r):
    path = os.path.join(a.session, CSV)
    old = load(path)
    n = max((int(x["run"]) for x in old), default=0) + 1
    t0 = time.monotonic()
    while not r.site and time.monotonic() - t0 < 10:
        time.sleep(0.2)
    if a.lat is not None and a.lon is not None:
        lat, lon = a.lat, a.lon
    elif r.site and r.site.get("site_set"):
        lat, lon = r.site["site_lat"], r.site["site_lon"]
    else:
        raise RuntimeError("robot nie ma ustawionego miejsca (szerokosc/dlugosc) - podaj --lat i --lon")
    az, el = sun_position(time.time(), lat, lon)
    print(f"slonce teraz: azymut {az:.0f} st, wysokosc {el:.0f} st")
    if el < 10:
        print("  UWAGA: slonce ponizej 10 st, robot nie uzywa takich pomiarow")
    g0 = tags0 = None
    for k in range(8):
        turn = 45 * k
        print(f"\nustawienie {k + 1}/8: "
              + ("przodem wzdluz sciany (zapamietaj, w ktora strone patrzy przod)" if not k
                 else f"{turn} st w prawo od pierwszego"))
        ask = a.recznie or not k
        while True:
            if not a.recznie and k and not turn_to(r, turn, g0):
                if input("  Enter = sprobuj jeszcze raz, q = koniec ").strip() == "q":
                    return
                continue
            if ask:
                lx = light(r)
                q = input((f"  teraz {lx:.0f} lx. " if lx is not None else "  brak danych z glowicy. ")
                          + "Ustaw, odsun sie (bez cienia na kopule). Enter = pomiar, q = koniec ")
                if q.strip() == "q":
                    return
            else:
                time.sleep(2)
            th, tags = gyro(r)
            if not k:
                g0, tags0 = th, tags
            res = measure(r, a.czas, a.min_lux)
            th2, tags = gyro(r)
            if tags != tags0 and not a.recznie:
                raise RuntimeError("robot zobaczyl palik i poprawil kat - zaslon paliki i zacznij od nowa")
            if res and (a.recznie or abs(wrap(th2 - th)) <= 3):
                break
            if res:
                print(f"  robot obrocil sie w czasie pomiaru o {wrap(th2 - th):.1f} st")
            ask = True
            print("  ten pomiar odrzucam. Mozesz przesunac robota do slonca, kat zostaje z zyroskopu")
        if not a.recznie:
            turn = round(-wrap(th + wrap(th2 - th) / 2 - g0) % 360, 1)
        v, good = res
        m = cmean([x["az_deg"] for x in good])
        dev = [wrap(x["az_deg"] - m) for x in good]
        now = time.time()
        az, el = sun_position(now - a.czas / 2, lat, lon)
        lux = [statistics.median(x["lux"][i] for x in v) for i in range(4)]
        append(path, dict(zip(FIELDS, [
            datetime.now(timezone.utc).isoformat(timespec="seconds"), n, k + 1, turn,
            round(az, 2), round(el, 2), round(m % 360, 2), round(statistics.pstdev(dev), 2),
            len(good), len(v) - len(good), max(lux), *lux,
            r.last.get("nav_sun", {}).get("gate", ""), r.last.get("pose", {}).get("th_deg", "")])), FIELDS)
        print(f"  slonce wzgledem przodu robota: {m % 360:.1f} st w prawo "
              f"(rozrzut {statistics.pstdev(dev):.1f}), {max(lux):.0f} lx")
    if a.recznie:
        return
    print("\npowrot do kierunku startu")
    if not turn_to(r, 0, g0):
        return
    while True:
        q = input("  O ile stopni przod odstaje od sciany? W lewo +, w prawo - (0 = rowno) > ")
        try:
            wall = float(q.replace(",", "."))
            break
        except ValueError:
            print("  potrzebna jest liczba")
    append(os.path.join(a.session, END_CSV), dict(zip(END_FIELDS, [
        datetime.now(timezone.utc).isoformat(timespec="seconds"), n,
        round(wrap(gyro(r)[0] - g0), 1), wall])), END_FIELDS)


def shade(a, r):
    path = os.path.join(a.session, SHADE_CSV)
    first = len(load(path)) + 1
    for n in range(first, first + 3):
        if input(f"\ncien {n - first + 1}/3: zaslon kopule od slonca, odsun sie. Enter = pomiar, q = koniec ").strip() == "q":
            return
        r.samples = []
        time.sleep(a.czas)
        v = [m["lux"] for _, m in r.samples]
        if len(v) < a.czas / 4:
            raise RuntimeError(f"za malo pomiarow ({len(v)}) - lacze albo glowica")
        lux = [statistics.median(x[i] for x in v) for i in range(4)]
        append(path, dict(zip(SHADE_FIELDS, [
            datetime.now(timezone.utc).isoformat(timespec="seconds"), n,
            round(contrast(lux), 2), max(lux), *lux])), SHADE_FIELDS)
        print(f"  kontrast {contrast(lux):.2f}, {max(lux):.0f} lx")


def load(path):
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def report(a):
    rows = load(os.path.join(a.session, CSV))
    dark = load(os.path.join(a.session, SHADE_CSV))
    if not rows:
        print("brak wynikow")
        return
    run_id = a.seria or rows[-1]["run"]
    rows = [x for x in rows if x["run"] == run_id]
    if not rows:
        print(f"brak serii {run_id}")
        return
    # Kat zawsze z lux: w head-v0.14.0 (31.12.2026) meas_az mialo wycofana poprawke.
    meas = [math.degrees(math.atan2(l[1] - l[3], l[0] - l[2])) % 360 for l in map(luxes, rows)]
    con = [contrast(luxes(x)) for x in rows]
    fit = cmean([float(x["sun_az"]) - m - float(x["turn_deg"]) for x, m in zip(rows, meas)]) % 360
    known = a.sciana is not None
    ref = a.sciana if known else fit
    print(f"\nseria {run_id}, ustawien {len(rows)} z 8")
    print("  nr  obrot  slonce NOAA  zmierzony  oczekiwany    blad      lx  kontrast")
    errs = []
    for x, m, c in zip(rows, meas, con):
        want = float(x["sun_az"]) - ref - float(x["turn_deg"])
        e = wrap(m - want)
        errs.append(e)
        print(f"  {x['nr']:>2} {x['turn_deg']:>6} {float(x['sun_az']):12.1f} {m:10.1f} "
              f"{want % 360:11.1f} {e:+7.1f} {float(x['lux_max']):7.0f} {c:9.2f}")
    worst = max(abs(e) for e in errs)
    print(f"blad: najwiekszy {worst:.1f} st, sredni {statistics.mean(abs(e) for e in errs):.1f} st (limit {LIMIT})")
    print(f"azymut przodu w ustawieniu 1 wedlug samego krzyza: {fit:.1f} st")
    for x in load(os.path.join(a.session, END_CSV)):
        if x["run"] == run_id:
            print(f"blad zyroskopu po pelnym obrocie: {wrap(float(x['gyro_deg']) - float(x['wall_deg'])):+.1f} st")
    dcon = [contrast(luxes(x)) for x in dark]
    print(f"kontrast w sloncu {min(con):.2f}-{max(con):.2f}, w cieniu "
          + (f"{min(dcon):.2f}-{max(dcon):.2f} ({len(dcon)} pomiarow)" if dcon else "brak pomiarow (--cien)")
          + f", prog {CONTRAST}")
    print(f"slonce rozpoznane w {sum(direct(luxes(x)) for x in rows)} z {len(rows)} ustawien, "
          f"cien w {sum(not direct(luxes(x)) for x in dark)} z {len(dark)} (kontrast i {MIN_LUX} lx)")
    dim = [x["nr"] for x in rows if float(x["lux_max"]) < MIN_LUX]
    missing = []
    if len(rows) < 8:
        missing.append("pelnej serii 8 ustawien")
    if dim:
        missing.append(f"pelnego slonca w ustawieniu {', '.join(dim)} (ponizej {MIN_LUX} lx)")
    if len(dcon) < 3:
        missing.append("3 pomiarow w cieniu (--cien)")
    if not known:
        missing.append("azymutu z mapy (--sciana); bez niego blad to tylko rozrzut")
    if missing:
        print("F-01 bez oceny, brakuje: " + "; ".join(missing))
        return
    ok = worst <= LIMIT and all(direct(luxes(x)) for x in rows) and not any(direct(luxes(x)) for x in dark)
    print(f"F-01: {'ZALICZONE' if ok else 'NIEZALICZONE'}")


def main():
    p = parser(__doc__)
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
    p.add_argument("--seria", help="ktora serie pokazac w raporcie (domyslnie ostatnia)")
    p.add_argument("--cien", action="store_true", help="3 pomiary w cieniu zamiast serii w sloncu")
    p.add_argument("--recznie", action="store_true", help="bez samodzielnego obrotu")
    p.add_argument("--sciana", type=float, help="azymut przodu robota w ustawieniu 1, z mapy")
    p.add_argument("--czas", type=float, default=60, help="pomiar w jednym ustawieniu [s]")
    p.add_argument("--min-lux", type=float, default=MIN_LUX, help="ponizej tego pomiar odrzucony")
    p.add_argument("--lat", type=float)
    p.add_argument("--lon", type=float)
    a = p.parse_args()
    if not a.raport:
        if a.user and not a.password:
            a.password = getpass.getpass("haslo MQTT: ")
        os.makedirs(a.session, exist_ok=True)
        r = SunRobot(a)
        try:
            (shade if a.cien else run)(a, r)
        except (KeyboardInterrupt, EOFError):
            print("\nprzerwane")
        except RuntimeError as e:
            print("blad:", e)
        except subprocess.SubprocessError:      # bez tresci polecenia: zawiera haslo
            print("blad: nie udalo sie wyslac komendy do brokera")
        finally:
            if not a.recznie and not a.cien:
                try:
                    r.cmd("goto", "stop", tries=4)
                except (subprocess.SubprocessError, OSError):
                    print("NIE UDALO SIE WYSLAC STOP - zatrzymaj robota z panelu")
            r.sub.terminate()
    report(a)


if __name__ == "__main__":
    main()
