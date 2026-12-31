"""Wykresy do rozdzialu 6 pracy.

  python3 tools/plots/thesis_figures.py traj.csv [katalog wyjsciowy]

traj.csv: components/flora_nav/host/replay --csv traj.csv --every 5 testy/2026-12-25-n02/10.log
Reszta danych prosto z testy/. Wynik: docs/wykresy/*.pdf (szerokosc 78 mm, pol strony).
"""
import csv
import sys
from datetime import datetime
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parents[2]
TESTY = ROOT / "testy"
OUT = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "docs" / "wykresy"
W = 3.07  # cale, 78 mm
BLUE, GREY, ORANGE = "#0B5CAD", "#6B6B6B", "#B84A00"

plt.rcParams.update({
    "font.family": "serif", "font.serif": ["TeX Gyre Termes", "Liberation Serif", "Times New Roman"],
    "mathtext.fontset": "stix", "font.size": 9, "axes.labelsize": 9, "legend.fontsize": 8,
    "xtick.labelsize": 8, "ytick.labelsize": 8, "axes.spines.top": False, "axes.spines.right": False,
    "axes.linewidth": 0.7, "legend.frameon": False, "pdf.fonttype": 42, "axes.grid": True,
    "grid.color": "#E4E4E4", "grid.linewidth": 0.5, "axes.axisbelow": True,
})


def rows(p):
    with open(p) as f:
        return list(csv.DictReader(f))


def save(fig, name):
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / f"{name}.pdf")
    fig.savefig(OUT / f"{name}.png", dpi=300)


def comma(v, _=None):
    return f"{v:g}".replace(".", ",").replace("-", "\u2212")


def tor(path):
    """Tor 14,4 m: same kola i filtr pelny (kolumny 1-2 i 5-6 w CSV z replay)."""
    with open(path) as f:
        d = [[float(v) for v in r[:7]] for r in list(csv.reader(f))[1:]]
    m = lambda i: [r[i] / 1000 for r in d]
    fig, ax = plt.subplots(figsize=(W, 3.1), layout="constrained")
    ax.plot(m(5), m(6), color=GREY, lw=0.9, ls=(0, (4, 1.5)), label="same koła")
    ax.plot(m(1), m(2), color=BLUE, lw=1.3, label="filtr pełny")
    ax.plot([0, 1, 1, .2], [0, 0, 1.5, 1.5], ls="", marker="o", ms=5, mfc="white", mec="black", mew=.9, label="cele")
    ax.plot([2, 2], [0, 1.5], ls="", marker="s", ms=6, color="black", label="paliki")
    ax.plot(m(5)[-1:], m(6)[-1:], ls="", marker="X", ms=7, color=GREY, mec="white", mew=.6, label="koniec, same koła")
    ax.plot(m(1)[-1:], m(2)[-1:], ls="", marker="X", ms=7, color=BLUE, mec="white", mew=.6, label="koniec, filtr pełny")
    ax.set_aspect("equal")
    ax.margins(.06)
    ax.set_xlabel("x [m]"); ax.set_ylabel("y [m]")
    ax.xaxis.set_major_locator(plt.MultipleLocator(.5)); ax.yaxis.set_major_locator(plt.MultipleLocator(.5))
    ax.xaxis.set_major_formatter(comma); ax.yaxis.set_major_formatter(comma)
    fig.legend(loc="outside lower center", ncols=2, columnspacing=1, handletextpad=.5)
    save(fig, "tor-n01")


def podlewanie():
    t = lambda s: datetime.fromisoformat(s)
    t0 = t("2026-12-31T15:13:55.288+00:00")
    d = {r["time"]: r for f in ("soil.csv", "soil_2.csv") for r in rows(TESTY / "2026-12-31-podlewanie" / f)}
    x = [((t(k) - t0).total_seconds() / 60, float(r["pct"])) for k, r in sorted(d.items()) if r["pct"]]
    x = [p for p in x if -1 <= p[0] <= 4]
    fig, ax = plt.subplots(figsize=(W, 2.5), layout="constrained")
    ax.axvspan(0, 18.8 / 60, color="#9CC3E6", lw=0)
    ax.axvspan(18.8 / 60, 137.8 / 60, color="#EEF4FA", lw=0)
    for v, s in ((50, "próg dolny 50%"), (65, "próg górny 65%")):
        ax.axhline(v, color=ORANGE, lw=.9, ls="--")
        ax.text(4, v + 1.2, s, ha="right", va="bottom", color=ORANGE, fontsize=8)
    ax.plot([p[0] for p in x], [p[1] for p in x], color=BLUE, lw=1.1)
    ax.text(.16, 107, "dawka", ha="center", fontsize=8)
    ax.text(1.35, 107, "wsiąkanie", ha="center", fontsize=8)
    ax.set_xlim(-1, 4.05); ax.set_ylim(0, 113)
    ax.set_yticks([0, 20, 40, 60, 80, 100])
    ax.xaxis.set_major_formatter(comma)
    ax.set_xlabel("Czas od początku dawki [min]"); ax.set_ylabel("Wilgotność gleby [%]")
    save(fig, "podlewanie-r02")


def slonce():
    def pts(p, run=None):
        o = []
        for r in rows(p):
            if run and r["run"] != run:
                continue
            e = [float(r[f"lux_{i}"]) for i in range(4)]
            o.append((max(e) / 1000, (max(e) - min(e)) / (max(e) + min(e))))
        return o
    g = [("słońce, seria 1", pts(TESTY / "2026-12-31-f01/f01.csv", "1"), "^", "white", ORANGE),
         ("słońce, seria 2", pts(TESTY / "2026-12-31-f01/f01.csv", "2"), "o", ORANGE, ORANGE),
         ("słońce za chmurami", pts(TESTY / "2026-12-28-f01/f01.csv"), "s", "white", GREY),
         ("cień", pts(TESTY / "2026-12-31-f01/f01_cien.csv"), "D", BLUE, BLUE)]
    fig, ax = plt.subplots(figsize=(W, 2.9), layout="constrained")
    ax.fill_between([15, 80], .55, .9, color="#FDEBDD", lw=0)
    ax.plot([15, 15, 80], [.9, .55, .55], color="black", lw=.8, ls="--")
    for n, p, mk, fc, ec in g:
        ax.plot([a for a, _ in p], [b for _, b in p], ls="", marker=mk, ms=4.5, mfc=fc, mec=ec, mew=.9, label=n)
        print(n, [(round(a, 1), round(b, 2)) for a, b in p])
    ax.set_xscale("log"); ax.set_xlim(.2, 80); ax.set_ylim(.25, .9)
    ax.set_xticks([.3, 1, 3, 10, 30]); ax.minorticks_off(); ax.xaxis.set_major_formatter(comma)
    ax.yaxis.set_major_formatter(comma)
    ax.text(14, .87, "światło\nbezpośrednie", ha="right", va="top", fontsize=8)
    ax.set_xlabel("Natężenie, najjaśniejszy czujnik [klx]"); ax.set_ylabel("Kontrast czujników")
    fig.legend(loc="outside lower center", ncols=2, columnspacing=1, handletextpad=.3)
    save(fig, "kontrast-f01")


tor(sys.argv[1]); podlewanie(); slonce()
