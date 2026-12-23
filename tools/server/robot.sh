#!/usr/bin/env bash
# Konta robotow na serwerze: login do brokera i do /ota/.
# Login = numer seryjny, a ACL daje kazdemu tylko flora/<login>/#.
#
#   sudo ./robot.sh add <numer> < plik-z-haslem    nowy robot albo nowe haslo
#   sudo ./robot.sh remove <numer>                 odlacza od razu
#   ./robot.sh list
#
# Numer i haslo tworzy tools/factory/new_robot.py. Nie dotyczy robot1, ktory
# ma haslo w .env (setup.sh).
set -euo pipefail
cd "$(dirname "$0")"

usage() { sed -n '5,7s/^# *//p' "$0" >&2; exit 2; }
passwd_tool() { docker run --rm -v "$PWD/mosquitto:/m" eclipse-mosquitto:2.0.20 mosquitto_passwd "$@"; }

cmd="${1:-}" serial="${2:-}"
if [ "$cmd" = list ]; then
    find robots -name '*.caddy' 2>/dev/null | sed 's#.*/##; s/\.caddy$//' | sort
    exit 0
fi
# Wzorzec odsiewa tez konta "panel", "telegraf" i "robot1".
[[ "$serial" =~ ^fl-[a-z0-9]{4,16}$ ]] || usage

case "$cmd" in
add)
    IFS= read -r pass || true
    if ! [[ "$pass" =~ ^[A-Za-z0-9]{16,64}$ ]]; then
        echo "robot.sh: haslo na wejsciu musi miec 16-64 litery i cyfry" >&2
        exit 2
    fi
    hash=$(docker run --rm caddy:2.8.4 caddy hash-password --plaintext "$pass")
    mkdir -p robots
    passwd_tool -b /m/passwd "$serial" "$pass"
    echo "$serial $hash" > "robots/$serial.caddy"
    ;;
remove)
    passwd_tool -D /m/passwd "$serial"
    rm -f "robots/$serial.caddy"
    ;;
*) usage ;;
esac

# Wczytanie na zywo - pozostale roboty nie traca polaczenia.
docker compose kill -s HUP mosquitto 2>/dev/null || { echo "robot.sh: broker nie dziala" >&2; exit 1; }
docker compose exec -T caddy caddy reload --config /etc/caddy/Caddyfile
echo "$serial: $cmd, gotowe"
