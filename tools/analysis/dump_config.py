#!/usr/bin/env python3
"""
Zrzut stanu nastaw robota: wszystkie wiadomosci RETAINED pod flora/<robot>/#
(config_auto, config_nav, config_tags/<id>, wyniki kalibracji, ...) do JSON.

Po co: w kazdej sesji testowej ma byc zapisane, z jakimi nastawami ja
robiono. Nastawy siedza w NVS robota i zmieniaja sie z panelu, wiec bez
zrzutu po tygodniu nie wiadomo, czym rozni sie przejazd 3 od 5.

  tools/analysis/dump_config.py testy/2026-12-16-uruchomienie
  -> testy/2026-12-16-uruchomienie/config_<czas UTC>.json

Wymaga mosquitto_sub 2.x (--retained-only).
"""
import argparse
import json
import os
import subprocess
import sys
from datetime import datetime, timezone

from mqttargs import add_broker_args, broker_args


def main():
    p = argparse.ArgumentParser(description=__doc__, add_help=False,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--help", action="help")
    p.add_argument("session", help="katalog sesji")
    p.add_argument("-W", "--wait", type=int, default=4, help="ile sekund zbierac [4]")
    add_broker_args(p)
    a = p.parse_args()

    cmd = ["mosquitto_sub", *broker_args(a), "-t", f"flora/{a.robot}/#",
           "-v", "--retained-only", "-W", str(a.wait)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    # -W konczy sie kodem 27 (timeout) - to normalne zakonczenie.
    if r.returncode not in (0, 27):
        print(r.stderr.strip() or f"mosquitto_sub: kod {r.returncode}", file=sys.stderr)
        return 1

    prefix = f"flora/{a.robot}/"
    out = {}
    for line in r.stdout.splitlines():
        topic, _, payload = line.partition(" ")
        key = topic[len(prefix):] if topic.startswith(prefix) else topic
        try:
            out[key] = json.loads(payload)
        except json.JSONDecodeError:
            out[key] = payload
    if not out:
        print("brak wiadomosci retained - robot podlaczony? zly broker?", file=sys.stderr)
        return 1

    os.makedirs(a.session, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    path = os.path.join(a.session, f"config_{stamp}.json")
    with open(path, "w") as f:
        json.dump(dict(sorted(out.items())), f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"{len(out)} tematow -> {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
