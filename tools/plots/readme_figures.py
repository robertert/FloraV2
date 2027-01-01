#!/usr/bin/env python3
"""
Wykresy do README z zapisanych przejazdow.

Uzycie (z katalogu glownego repo):
    python3 tools/plots/readme_figures.py          # wykres z README (localization.png)
    python3 tools/plots/readme_figures.py --all    # takze starsze, z testy/2026-11-22-plansza/

Wynik: docs/img/*.png. Dane to CSV z tools/telemetry/export_run.py, wiec
wykresy da sie odtworzyc bez robota i bez serwera.
"""
import csv
import os
import sys
from datetime import datetime

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DATA = os.path.join(ROOT, "testy", "2026-11-22-plansza")
OUT = os.path.join(ROOT, "docs", "img")

plt.rcParams.update({
    "figure.dpi": 110, "savefig.dpi": 160, "font.size": 10,
    "axes.grid": True, "grid.alpha": 0.3, "axes.spines.top": False, "axes.spines.right": False,
})

VARIANTS = [
    ("pose", "full filter (odometry + heading + tags)", "#2563eb"),
    ("pose_odom_tags", "odometry + AprilTags", "#16a34a"),
    ("pose_odom", "odometry only", "#d97706"),
    ("pose_head", "odometry + magnetometer heading", "#9333ea"),
]


def t(s):
    return datetime.fromisoformat(s)


def load(run, name, since=None):
    path = os.path.join(DATA, run, name + ".csv")
    rows = []
    with open(path) as f:
        for r in csv.DictReader(f):
            if since and r["time"] < since:
                continue
            rows.append(r)
    return rows


def trajectory():
    run = "3-z-magnetometrem-po-track-cal"
    since = "2026-11-22T17:34:29"          # pose_reset na (0, 0)
    fig, ax = plt.subplots(figsize=(6.2, 6.0))
    # Plansza 2,5 x 2 m, kratka 0,5 m. Na wykresie jak z gory: x w gore, y w lewo.
    for x in range(-1000, 1001, 500):
        ax.plot([1000, -1500], [x, x], color="#cbd5e1", lw=0.8, zorder=0)
    for y in range(-1500, 1001, 500):
        ax.plot([y, y], [-1000, 1000], color="#cbd5e1", lw=0.8, zorder=0)
    for key, label, color in VARIANTS:
        rows = load(run, key, since)
        ax.plot([float(r["y_mm"]) for r in rows], [float(r["x_mm"]) for r in rows],
                color=color, lw=1.6, label=label, alpha=0.9)
    pts = [(0, 0), (500, 0), (500, -500), (0, -500), (-500, -500), (-500, 0), (1000, 1000), (-500, 1000)]
    ax.scatter([p[1] for p in pts], [p[0] for p in pts], marker="+", s=140, color="black",
               zorder=5, label="ground-truth stops")
    ax.scatter([0], [1485], marker="s", s=90, color="black", zorder=5)
    ax.annotate("AprilTag id 0", (0, 1485), textcoords="offset points", xytext=(8, -4))
    ax.set_xlim(1200, -1700)               # +y w lewo
    ax.set_ylim(-1200, 1650)
    ax.set_aspect("equal")
    ax.set_xlabel("y [mm] (left +)")
    ax.set_ylabel("x [mm] (forward +)")
    ax.set_title("Indoor test course: estimated trajectories")
    ax.legend(loc="lower left", fontsize=8, framealpha=0.95)
    fig.tight_layout()
    fig.savefig(os.path.join(OUT, "trajectory.png"))
    plt.close(fig)


def pid_step():
    rows = load("4-strojenie-pid", "pid")
    def window(t0, t1):
        sel = [r for r in rows if t0 <= r["time"] <= t1]
        out, prev = [], None
        for r in sel:                       # serie identycznych probek z tunelu - jedna
            key = (r["sp_l"], r["v_l"], r["v_r"])
            if key != prev:
                out.append(r)
            prev = key
        base = t(out[0]["time"])
        return out, [(t(r["time"]) - base).total_seconds() for r in out]

    fig, axes = plt.subplots(1, 2, figsize=(9.5, 3.4), sharey=True)
    for ax, (t0, t1, title) in zip(axes, [
        ("2026-11-22T18:07:46", "2026-11-22T18:07:52", "Feed-forward only"),
        ("2026-11-22T18:09:35", "2026-11-22T18:09:41", "Tuned PI + feed-forward"),
    ]):
        w, ts = window(t0, t1)
        ax.plot(ts, [float(r["sp_l"]) for r in w], color="black", lw=1.4, ls="--", label="setpoint")
        # Probki przez tunel UART przychodza nierowno (3-5/s) - kropki pokazuja,
        # gdzie naprawde byl pomiar, linia to tylko polaczenie.
        ax.plot(ts, [float(r["v_l"]) for r in w], color="#2563eb", lw=1.0, marker="o", ms=3,
                label="left wheel")
        ax.plot(ts, [float(r["v_r"]) for r in w], color="#dc2626", lw=1.0, marker="o", ms=3,
                label="right wheel")
        ax.set_title(title)
        ax.set_xlabel("time [s]")
    axes[0].set_ylabel("wheel speed [mm/s]")
    axes[0].legend(fontsize=8)
    fig.suptitle("Wheel speed loop: 150 mm/s step on the floor (right wheel 9% weaker)", fontsize=10)
    fig.tight_layout()
    fig.savefig(os.path.join(OUT, "pid_step.png"))
    plt.close(fig)


def errors():
    # Sredni blad pozycji w punktach kontrolnych [mm], z docs/DZIENNIK_TESTOW.md.
    labels = ["odometry", "odometry\n+ tags", "odometry\n+ magnetometer", "full filter"]
    before = [54, 54, 59, 64]       # przejazd 2 (rozstaw 390 mm), te same 7 punktow
    after = [59, 46, 69, 58]        # przejazd 3 (rozstaw 384,7 mm z track_cal)
    x = range(len(labels))
    fig, ax = plt.subplots(figsize=(6.4, 3.4))
    ax.bar([i - 0.2 for i in x], before, width=0.4, color="#94a3b8", label="before track-width calibration")
    ax.bar([i + 0.2 for i in x], after, width=0.4, color="#2563eb", label="after")
    for i, (b, a) in enumerate(zip(before, after)):
        ax.text(i - 0.2, b + 1, str(b), ha="center", fontsize=8)
        ax.text(i + 0.2, a + 1, str(a), ha="center", fontsize=8)
    ax.set_xticks(list(x))
    ax.set_xticklabels(labels, fontsize=8)
    ax.set_ylabel("mean position error [mm]")
    ax.set_title("Position error at 7 checkpoints (end-of-route heading error: -23.5 to -2.8 deg)",
                 fontsize=9)
    ax.set_ylim(0, 85)
    ax.legend(fontsize=8, loc="upper center", ncol=2, frameon=False)
    fig.tight_layout()
    fig.savefig(os.path.join(OUT, "position_errors.png"))
    plt.close(fig)


def heading_jump():
    run = "1-bez-magnetometru-przed-track-cal"
    since, until = "2026-11-22T01:57:30", "2026-11-22T02:00:30"
    att = [r for r in load(run, "attitude", since) if r["time"] <= until]
    full = [r for r in load(run, "pose", since) if r["time"] <= until]
    ot = [r for r in load(run, "pose_odom_tags", since) if r["time"] <= until]
    base = t(since + "+00:00")
    def ts(rows):
        return [(t(r["time"]) - base).total_seconds() for r in rows]
    fig, (a1, a2) = plt.subplots(2, 1, figsize=(7.2, 4.6), sharex=True)
    # Kurs rozwiniety (bez skoku 359 -> 0), zeby widac bylo obrot i skok osobno.
    hd, prev, off = [], None, 0.0
    for r in att:
        h = float(r["hdg_deg"])
        if prev is not None and h - prev > 180: off -= 360
        if prev is not None and prev - h > 180: off += 360
        hd.append(h + off); prev = h
    a1.plot(ts(att), hd, color="#9333ea", lw=1.4)
    k = max(range(1, len(hd)), key=lambda i: abs(hd[i] - hd[i - 1]))
    a1.annotate("154 deg jump,\nrobot standing still", (ts(att)[k], hd[k]), xytext=(25, 15),
                textcoords="offset points", fontsize=8, arrowprops=dict(arrowstyle="->", lw=0.8))
    a1.set_ylabel("head heading [deg]")
    a1.set_title("Before the fix: magnetometer resync jumps the heading by 154 deg", fontsize=10)
    a2.plot(ts(full), [float(r["y_mm"]) for r in full], color="#2563eb", lw=1.6, label="full filter")
    a2.plot(ts(ot), [float(r["y_mm"]) for r in ot], color="#16a34a", lw=1.6, label="odometry + tags")
    a2.set_ylabel("y [mm]")
    a2.set_xlabel("time [s]")
    a2.legend(fontsize=8)
    fig.tight_layout()
    fig.savefig(os.path.join(OUT, "heading_jump.png"))
    plt.close(fig)


def localization():
    """N-01, 14,4 m bez resetu: to samo nagranie, trzy zestawy czujnikow."""
    with open(os.path.join(ROOT, "docs", "wykresy", "warianty-n01.csv")) as f:
        rows = list(csv.DictReader(f))
    tape = (0.0, -40.0)                    # pomiar tasma na koncu, n01.csv
    fig, axes = plt.subplots(1, 3, figsize=(10, 4.3), sharex=True, sharey=True)
    for ax, (key, label, color) in zip(axes, [
        ("odom", "Wheel odometry only", "#6b7280"),
        ("head", "Wheels + magnetometer", "#d97706"),
        ("full", "Full filter (runs on the robot)", "#2563eb"),
    ]):
        x = [float(r[key + "_x"]) for r in rows]
        y = [float(r[key + "_y"]) for r in rows]
        err = ((x[-1] - tape[0]) ** 2 + (y[-1] - tape[1]) ** 2) ** 0.5
        ax.plot([0, 1, 1, 0.2, 0], [0, 0, 1.5, 1.5, 0], color="#9ca3af", lw=1, ls="--", label="planned route")
        ax.plot([v / 1000 for v in x], [v / 1000 for v in y], color=color, lw=1.6, label="estimated path")
        ax.plot(tape[0] / 1000, tape[1] / 1000, "o", ms=11, mfc="none", mec="black", mew=1.5,
                ls="", label="true end (tape measure)")
        ax.plot(x[-1] / 1000, y[-1] / 1000, "X", ms=9, color="#dc2626", mec="white", ls="",
                label="estimated end")
        ax.set_title(f"{label}\nend error {err:.0f} mm", fontsize=10)
        ax.set_aspect("equal")
        ax.set_xlabel("x [m]")
    axes[0].set_ylabel("y [m]")
    h, n = axes[2].get_legend_handles_labels()
    fig.legend(h, n, loc="lower center", ncol=4, frameon=False, fontsize=9)
    fig.tight_layout(rect=(0, 0.06, 1, 1))
    fig.savefig(os.path.join(OUT, "localization.png"))
    plt.close(fig)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    localization()
    if "--all" in sys.argv:
        trajectory()
        pid_step()
        errors()
        heading_jump()
    print("wykresy w", OUT)
