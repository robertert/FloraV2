#!/usr/bin/env python3
"""Numer seryjny i haslo dla nowego robota.

    . ~/.espressif/tools/activate_idf_v6.1.sh
    pip install segno          # raz, do kodu QR na naklejce
    python tools/factory/new_robot.py

Tworzy katalog ~/flora-robots/<numer>/ (poza repo, bo repo jest publiczne):
    fctry.bin   obraz partycji "fctry", ten sam do bryly i do glowicy
    haslo       haslo do serwera, na wejscie robot.sh
    naklejka.html   numer i kod parowania z QR dla apki, do wydruku
i wypisuje, co zrobic dalej. Zachowaj ten katalog: po erase-flash wgrywa sie
z niego ten sam numer, a na serwerze zostaje tylko skrot hasla.
"""
import argparse
import os
import secrets
import subprocess
import sys
import tempfile
from pathlib import Path

try:
    import segno
except ImportError:
    sys.exit("Brak biblioteki do kodu QR: pip install segno")

ALPHABET = "abcdefghjkmnpqrstuvwxyz23456789"    # bez i, l, o, 0, 1 - latwe do przepisania
SIZE = 0x6000                                   # hub/partitions.csv, node/partitions.csv

p = argparse.ArgumentParser(description="Numer seryjny i haslo dla nowego robota.")
p.add_argument("--out", type=Path, default=Path.home() / "flora-robots")
a = p.parse_args()

idf = os.environ.get("IDF_PATH")
if not idf:
    sys.exit("Brak IDF_PATH - najpierw aktywuj ESP-IDF.")
repo = Path(__file__).resolve().parents[2]
if a.out.resolve().is_relative_to(repo):
    sys.exit("Katalog z haslami musi byc poza repo.")

serial = "fl-" + "".join(secrets.choice(ALPHABET) for _ in range(6))
password = secrets.token_hex(16)
# Kod parowania Bluetooth (hub/main/hub_ble.h), drukowany na naklejce.
pop = "".join(secrets.choice(ALPHABET) for _ in range(8))

os.umask(0o077)
d = a.out / serial
d.mkdir(parents=True)
with tempfile.TemporaryDirectory() as t:
    csv = Path(t) / "fctry.csv"
    csv.write_text("key,type,encoding,value\nid,namespace,,\n"
                   f"serial,data,string,{serial}\npass,data,string,{password}\npop,data,string,{pop}\n")
    r = subprocess.run([sys.executable, f"{idf}/components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py",
                        "generate", str(csv), str(d / "fctry.bin"), hex(SIZE)], capture_output=True, text=True)
if r.returncode or (d / "fctry.bin").stat().st_size != SIZE:
    sys.exit(f"nvs_partition_gen: {r.stdout}{r.stderr}")
(d / "haslo").write_text(password + "\n")
# Tresc czyta apka: parseLabel w ui/packages/core/src/ble.ts
qr = segno.make(f"flora://dodaj?s={serial}&k={pop}", error="m", micro=False)
(d / "naklejka.html").write_text(f"""<!doctype html><meta charset="utf-8"><title>{serial}</title>
<style>body{{margin:4mm;width:36mm;font:3.4mm/1.4 ui-monospace,monospace;text-align:center}}svg{{width:32mm;height:32mm}}</style>
{qr.svg_inline(omitsize=True)}<div><b>{serial}</b><br>kod {pop}</div>
""")

print(f"""Robot {serial}, pliki w {d}

1. Konto na serwerze:
   ssh flora 'sudo /opt/flora/tools/server/robot.sh add {serial}' < {d}/haslo

2. Kablem, osobno bryla (w hub/) i glowica (w node/):
   idf.py -p <port> flash
   python $IDF_PATH/components/partition_table/parttool.py -p <port> \\
     write_partition --partition-name fctry --input {d}/fctry.bin

3. Wydrukuj {d}/naklejka.html (bez skalowania) i naklej na robota.

4. W apce: Dodaj robota i skan naklejki. W panelu: robot {serial}""")
