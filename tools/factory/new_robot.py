#!/usr/bin/env python3
"""Numer seryjny i haslo dla nowego robota.

    . ~/.espressif/tools/activate_idf_v6.1.sh
    python tools/factory/new_robot.py

Tworzy katalog ~/flora-robots/<numer>/ (poza repo, bo repo jest publiczne):
    fctry.bin   obraz partycji "fctry", ten sam do bryly i do glowicy
    haslo       haslo do serwera, na wejscie robot.sh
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
# Potwierdzenie przy parowaniu przez Bluetooth. Jeszcze nieuzywane, ale zapisane
# od razu, zeby pozniej nie wgrywac tej partycji drugi raz.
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

print(f"""Robot {serial}, pliki w {d}

1. Konto na serwerze:
   ssh flora 'sudo /opt/flora/tools/server/robot.sh add {serial}' < {d}/haslo

2. Kablem, osobno bryla (w hub/) i glowica (w node/):
   idf.py -p <port> flash
   python $IDF_PATH/components/partition_table/parttool.py -p <port> \\
     write_partition --partition-name fctry --input {d}/fctry.bin

3. W apce i panelu: robot {serial}""")
