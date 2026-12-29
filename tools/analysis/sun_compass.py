#!/usr/bin/env python3
"""
F-01: kierunek slonca z krzyza VEML wobec obliczonego (NOAA). 8 ustawien co 45 st.

Robot stoi w pelnym sloncu, na poczatku rownolegle do sciany. Potem sam obraca sie co
45 st w prawo i w kazdym ustawieniu mierzy. Kat obrotu pochodzi z zyroskopu
(tele/pose_gyro_tags): ten wariant nie uzywa slonca ani kompasu, wiec pomiar nie
sprawdza sam siebie. Na koncu robot wraca do kierunku startu, a Ty oceniasz przy
scianie, o ile sie pomylil. --recznie = obracasz go sam, wedlug linii na podlodze.

  tools/analysis/sun_compass.py testy/2026-12-28-f01 -h <domena> -p 8883 -u panel \\
      --cafile /etc/ssl/cert.pem
  tools/analysis/sun_compass.py testy/2026-12-28-f01 --raport --sciana 172.5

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
LIMIT = 15


def wrap(d):
    return (d + 180) % 360 - 180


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


def load(path):
    if not os.path.exists(path):
        return []
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def report(a):
    rows = load(os.path.join(a.session, CSV))
    if not rows:
        print("brak wynikow")
        return
    last = rows[-1]["run"]
    rows = [x for x in rows if x["run"] == last]
    # Azymut przodu w ustawieniu 1, jaki wychodzi z kazdego pomiaru osobno.
    axis = [float(x["sun_az"]) - float(x["meas_az"]) - float(x["turn_deg"]) for x in rows]
    fit = cmean(axis) % 360
    known = a.sciana is not None
    ref = a.sciana if known else fit
    print(f"\nseria {last}, ustawien {len(rows)} z 8")
    print("  nr  obrot  slonce NOAA  zmierzony  oczekiwany    blad      lx")
    errs = []
    for x in rows:
        want = float(x["sun_az"]) - ref - float(x["turn_deg"])
        e = wrap(float(x["meas_az"]) - want)
        errs.append(e)
        print(f"  {x['nr']:>2} {x['turn_deg']:>6} {float(x['sun_az']):12.1f} {float(x['meas_az']):10.1f} "
              f"{want % 360:11.1f} {e:+7.1f} {float(x['lux_max']):7.0f}")
    worst = max(abs(e) for e in errs)
    print(f"blad: najwiekszy {worst:.1f} st, sredni {statistics.mean(abs(e) for e in errs):.1f} st")
    # Od head-v0.14.0 meas_az ma juz poprawke krzyza (head_sun_uncross); surowy kat z lux.
    raw = [math.degrees(math.atan2(float(x["lux_1"]) - float(x["lux_3"]),
                                   float(x["lux_0"]) - float(x["lux_2"]))) for x in rows]
    diff = [wrap(m - float(x["sun_az"]) + float(x["turn_deg"])) for m, x in zip(raw, rows)]
    ax = -a.sciana if known else cmean(diff)
    print(f"to samo bez poprawki w glowicy: najwiekszy {max(abs(wrap(q - ax)) for q in diff):.1f} st")
    print(f"azymut przodu w ustawieniu 1 wedlug samego krzyza: {fit:.1f} st")
    for x in load(os.path.join(a.session, END_CSV)):
        if x["run"] == last:
            print(f"blad zyroskopu po pelnym obrocie: {wrap(float(x['gyro_deg']) - float(x['wall_deg'])):+.1f} st")
    dim = sum(float(x["lux_max"]) < MIN_LUX for x in rows)
    if dim:
        print(f"UWAGA: {dim} z {len(rows)} ustawien ponizej {MIN_LUX} lx - robot sam odrzucilby takie swiatlo")
    if not known:
        print("BEZ --sciana to tylko rozrzut miedzy ustawieniami; podaj azymut z mapy, zeby ocenic F-01")
    elif dim:
        print(f"blad {'miesci sie w limicie' if worst <= LIMIT else 'przekracza limit'} {LIMIT} st, "
              "ale bez zaliczenia: za malo swiatla")
    elif len(rows) < 8:
        print("seria niepelna")
    else:
        print(f"F-01: {'ZALICZONE' if worst <= LIMIT else 'NIEZALICZONE'} (limit {LIMIT} st)")


def main():
    p = parser(__doc__)
    p.add_argument("--raport", action="store_true", help="tylko podsumowanie, bez robota")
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
            run(a, r)
        except (KeyboardInterrupt, EOFError):
            print("\nprzerwane")
        except RuntimeError as e:
            print("blad:", e)
        except subprocess.SubprocessError:      # bez tresci polecenia: zawiera haslo
            print("blad: nie udalo sie wyslac komendy do brokera")
        finally:
            if not a.recznie:
                try:
                    r.cmd("goto", "stop", tries=4)
                except (subprocess.SubprocessError, OSError):
                    print("NIE UDALO SIE WYSLAC STOP - zatrzymaj robota z panelu")
            r.sub.terminate()
    report(a)


if __name__ == "__main__":
    main()
