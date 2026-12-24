#!/usr/bin/env python3
"""Znaczniki tag36h11 na A4: jeden znacznik = 4 kartki do sklejenia.

Uzycie: python3 znaczniki/generuj.py [id ...]     (domyslnie 1 2 3)
Bok czarnego kwadratu 300 mm = docelowe FLORA_HEAD_TAG_SIZE_MM.
Kody z biblioteki apriltag, ktorej uzywa glowica (managed_components).
"""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "node/managed_components/liux-pro__apriltag/apriltag/tag36h11.c"

SIDE = 300.0            # czarny kwadrat, mm
M = SIDE / 8            # modul 37,5 mm
FULL = SIDE + 2 * M     # z biala ramka: 375 mm
HALF = FULL / 2         # jedna cwiartka: 187,5 mm
TAB = 10.0              # zakladka na klej
PW, PH = 210.0, 297.0
X0, Y0 = 6.0, 8.0       # rog pola wydruku na kartce
K = 72 / 25.4


def load():
    s = SRC.read_text()
    codes = [int(c, 16) for c in re.findall(r"0x([0-9a-fA-F]{16})UL", s)]
    bx = {int(i): int(v) for i, v in re.findall(r"bit_x\[(\d+)\] = (\d+)", s)}
    by = {int(i): int(v) for i, v in re.findall(r"bit_y\[(\d+)\] = (\d+)", s)}
    assert len(codes) == 587 and len(bx) == len(by) == 36
    return codes, bx, by


def grid(tag):
    """8x8 modulow, True = czarny."""
    codes, bx, by = load()
    g = [[True] * 8 for _ in range(8)]
    for i in range(36):
        if codes[tag] >> (35 - i) & 1:
            g[by[i]][bx[i]] = False
    return g


class Page:
    """Wspolrzedne w mm od lewego gornego rogu."""

    def __init__(self):
        self.o = []

    def rect(self, x, y, w, h):
        self.o.append(f"0 g {x*K:.4f} {(PH-y-h)*K:.4f} {w*K:.4f} {h*K:.4f} re f")

    def line(self, x1, y1, x2, y2, gray=0.55, w=0.15, dash=False):
        d = "[4 3] 0 d" if dash else "[] 0 d"
        self.o.append(f"{gray} G {w*K:.3f} w {d} {x1*K:.4f} {(PH-y1)*K:.4f} m "
                      f"{x2*K:.4f} {(PH-y2)*K:.4f} l S")

    def text(self, x, y, s, size=9, gray=0.0):
        s = s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")
        self.o.append(f"BT {gray} g /F1 {size} Tf {x*K:.3f} {(PH-y)*K:.3f} Td ({s}) Tj ET")


NAMES = {(0, 0): ("A", "lewa gorna"), (1, 0): ("B", "prawa gorna"),
         (0, 1): ("C", "lewa dolna"), (1, 1): ("D", "prawa dolna")}


def tile(tag, g, col, row):
    p = Page()
    # Zakladki (nadrukowany dalszy ciag wzoru): lewe kartki z prawej, gorne z dolu.
    tr, tb = (TAB if col == 0 else 0), (TAB if row == 0 else 0)
    wx, wy = col * HALF, row * HALF          # rog cwiartki w znaczniku
    ox, oy = X0, Y0
    w, h = HALF + tr, HALF + tb
    for r in range(8):
        for c in range(8):
            if not g[r][c]:
                continue
            x1, y1 = max((c + 1) * M, wx), max((r + 1) * M, wy)
            x2, y2 = min((c + 2) * M, wx + w), min((r + 2) * M, wy + h)
            if x2 > x1 and y2 > y1:
                # 0,05 mm zapasu wewnatrz pola, zeby nie bylo wlosowych szpar
                ex = 0.05 if c < 7 and g[r][c + 1] and x2 < wx + w else 0
                ey = 0.05 if r < 7 and g[r + 1][c] and y2 < wy + h else 0
                p.rect(ox + x1 - wx, oy + y1 - wy, x2 - x1 + ex, y2 - y1 + ey)
    # Linie ciecia (obrys) i linie styku (przerywane).
    for a in ((0, 0, w, 0), (0, h, w, h), (0, 0, 0, h), (w, 0, w, h)):
        p.line(ox + a[0], oy + a[1], ox + a[2], oy + a[3])
    if tr:
        p.line(ox + HALF, oy, ox + HALF, oy + h, dash=True)
    if tb:
        p.line(ox, oy + HALF, ox + w, oy + HALF, dash=True)
    if (col, row) == (0, 0):
        p.text(ox + 4, oy + 5, f"tag36h11  ID {tag}  300 mm  GORA", 8, 0.6)

    letter, name = NAMES[col, row]
    y = 217
    p.text(X0, y, f"ID {tag} - kartka {letter} ({name})", 15)
    p.text(X0, y + 7, "Druk: skala 100% / rzeczywisty rozmiar, A4 pionowo, BEZ dopasowania do strony. Papier matowy.")
    p.text(X0, y + 12, "Wytnij po szarej linii ciaglej. Linia przerywana to linia styku, nie tnij jej.")
    p.text(X0, y + 17, {
        "A": "Zakladki: z prawej (pod B) i na dole (pod C).",
        "B": "Lewa krawedz na linii przerywanej kartki A. Zakladka na dole (pod D).",
        "C": "Gorna krawedz na linii przerywanej kartki A. Zakladka z prawej (pod D).",
        "D": "Bez zakladek. Lewa i gorna krawedz na liniach przerywanych kartek C i B."}[letter])
    p.text(X0, y + 22, "Po sklejeniu czarny kwadrat musi miec 300 x 300 mm. Nie obcinaj bialej ramki (37,5 mm).")
    # Linijki kontrolne w obu osiach.
    ly = y + 32
    p.line(X0, ly, X0 + 100, ly, 0, 0.25)
    for i in range(11):
        p.line(X0 + 10 * i, ly - (3 if i % 5 == 0 else 1.5), X0 + 10 * i, ly, 0, 0.25)
    p.text(X0, ly + 5, "Kontrola: dokladnie 100 mm")
    vx = X0 + 130
    p.line(vx, ly - 5, vx, ly + 35, 0, 0.25)
    for i in range(5):
        p.line(vx, ly - 5 + 10 * i, vx + 3, ly - 5 + 10 * i, 0, 0.25)
    p.text(vx + 5, ly + 16, "Kontrola: dokladnie 40 mm")
    # Uklad kartek.
    s = 11
    for (c, r), (l, _) in NAMES.items():
        x, yy = X0 + c * s, ly + 11 + r * s
        for a in ((0, 0, s, 0), (0, s, s, s), (0, 0, 0, s), (s, 0, s, s)):
            p.line(x + a[0], yy + a[1], x + a[2], yy + a[3], 0, 0.6 if l == letter else 0.15)
        p.text(x + 4, yy + 7.5, l, 11, 0 if l == letter else 0.6)
    return p


def pdf(path, pages):
    objs = [b"<< /Type /Catalog /Pages 2 0 R /ViewerPreferences << /PrintScaling /None >> >>", b"",
            b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"]
    kids = []
    for p in pages:
        data = "\n".join(p.o).encode("ascii")
        n = len(objs) + 1
        kids.append(f"{n} 0 R")
        objs.append(f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {PW*K:.4f} {PH*K:.4f}] "
                    f"/Resources << /Font << /F1 3 0 R >> >> /Contents {n+1} 0 R >>".encode())
        objs.append(b"<< /Length %d >>\nstream\n" % len(data) + data + b"\nendstream")
    objs[1] = f"<< /Type /Pages /Count {len(kids)} /Kids [{' '.join(kids)}] >>".encode()
    out, off = b"%PDF-1.4\n", []
    for i, o in enumerate(objs, 1):
        off.append(len(out))
        out += b"%d 0 obj\n" % i + o + b"\nendobj\n"
    x = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
    out += b"".join(b"%010d 00000 n \n" % v for v in off)
    out += b"trailer << /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, x)
    path.write_bytes(out)


if __name__ == "__main__":
    ids = [int(a) for a in sys.argv[1:]] or [1, 2, 3]
    pages = [tile(t, grid(t), c, r) for t in ids for r in (0, 1) for c in (0, 1)]
    f = HERE / f"znaczniki_300mm_id_{'_'.join(map(str, ids))}.pdf"
    pdf(f, pages)
    print(f, len(pages), "stron")
