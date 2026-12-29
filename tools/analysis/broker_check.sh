#!/bin/sh
# Wymaganie T-01: broker odrzuca polaczenie bez szyfrowania albo bez
# poprawnych danych uwierzytelniajacych.
#
#   FLORA_MQTT_PASS=<haslo panel> tools/analysis/broker_check.sh <domena> [katalog_sesji]
#
# Zmienne (opcjonalne):
#   FLORA_MQTT_USER  konto do proby kontrolnej (domyslnie panel)
#   FLORA_MQTT_PASS  jego haslo - WYMAGANE, nie podawac w argumentach
#                    (zostaloby w historii powloki)
#   FLORA_CAFILE     CA do TLS (domyslnie /etc/ssl/cert.pem - Let's Encrypt;
#                    dla CA Caddy'ego z "Proby na laptopie" podaj jego plik)
#   ROBOT            robot1
#   PORT_PLAIN, PORT_TLS  1883 i 8883 (inne tylko do proby na lokalnym brokerze)
#
# Proby (kazda to jedno polaczenie mosquitto_sub z -d; o wyniku decyduje
# CONNACK z brokera, nie kod wyjscia klienta):
#   1. bez TLS, port 1883        -> brak polaczenia (port nie jest wystawiony)
#   2. bez TLS, port 8883        -> brak polaczenia (listener mowi tylko TLS)
#   3. TLS, bez loginu           -> odmowa (CONNACK != 0)
#   4. TLS, dobry login, zle haslo -> odmowa
#   5. TLS, nieistniejacy login  -> odmowa
#   6. TLS, poprawne dane        -> polaczono (kontrola: odmowy wyzej nie
#                                   wynikaja z braku sieci ani zlego adresu)
#
# W probach 1-2 klient wysyla FALSZYWE haslo, nie prawdziwe: bez TLS
# poszloby otwartym tekstem. Do kryterium to wystarcza, bo polaczenie
# konczy sie przed sprawdzeniem hasla - broker w ogole nie rozmawia bez
# szyfrowania, niezaleznie od danych.
#
# Wynik na ekranie; z katalogiem sesji takze t01.csv i t01.md.
# Kod wyjscia 0 = kryterium T-01 spelnione.
set -u

HOST=${1:-}
OUT=${2:-}
if [ -z "$HOST" ]; then
    sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
fi
USER_OK=${FLORA_MQTT_USER:-panel}
PASS_OK=${FLORA_MQTT_PASS:-}
CAFILE=${FLORA_CAFILE:-/etc/ssl/cert.pem}
ROBOT=${ROBOT:-robot1}
PP=${PORT_PLAIN:-1883}
PT=${PORT_TLS:-8883}
TOPIC="flora/$ROBOT/config_auto"
WAIT=6

if [ -z "$PASS_OK" ]; then
    echo "Ustaw FLORA_MQTT_PASS (haslo konta $USER_OK) - potrzebne do proby kontrolnej 6." >&2
    exit 2
fi
command -v mosquitto_sub >/dev/null || { echo "brak mosquitto_sub" >&2; exit 2; }
[ -r "$CAFILE" ] || { echo "brak pliku CA: $CAFILE (FLORA_CAFILE)" >&2; exit 2; }

FAKE="t01-$$-zle-haslo"
TMP=$(mktemp)
trap 'rm -f "$TMP"' EXIT
fails=0
rows=""

# try <nr> <opis> <oczekiwane: odmowa|polaczono> <argumenty mosquitto_sub...>
try() {
    nr=$1; desc=$2; expect=$3; shift 3
    mosquitto_sub -d -W "$WAIT" -C 1 -t "$TOPIC" "$@" >"$TMP" 2>&1
    code=$(sed -n 's/.*received CONNACK (\([0-9]*\)).*/\1/p' "$TMP" | head -n 1)
    if [ -z "$code" ]; then
        got="odmowa"
        why=$(grep -iE 'error|refused|timed out|unable|handshake|tls' "$TMP" | head -n 1 | tr -d '\r|')
        if [ -n "$why" ]; then why="brak CONNACK: $why"; else why="brak CONNACK (timeout ${WAIT} s)"; fi
    elif [ "$code" = 0 ]; then
        got="polaczono"; why="CONNACK 0"
    else
        got="odmowa"; why="CONNACK $code"
    fi
    if [ "$got" = "$expect" ]; then ok="tak"; else ok="NIE"; fails=$((fails + 1)); fi
    printf '%s  %-42s oczekiwane: %-9s wynik: %-9s %s  (%s)\n' "$nr" "$desc" "$expect" "$got" "$ok" "$why"
    rows="$rows$nr|$desc|$expect|$got|$ok|$why
"
}

NOW=$(date -u +%Y-%m-%dT%H:%M:%SZ)
echo "T-01: broker $HOST, $NOW"
# --no-tls: na porcie 8883 mosquitto_sub od 2.1 sam wlacza TLS.
try 1 "bez TLS, port $PP"                odmowa    --no-tls -h "$HOST" -p "$PP" -u "$USER_OK" -P "$FAKE"
try 2 "bez TLS, port $PT"                odmowa    --no-tls -h "$HOST" -p "$PT" -u "$USER_OK" -P "$FAKE"
try 3 "TLS, bez loginu"                  odmowa    -h "$HOST" -p "$PT" --cafile "$CAFILE"
try 4 "TLS, login $USER_OK, zle haslo"   odmowa    -h "$HOST" -p "$PT" --cafile "$CAFILE" -u "$USER_OK" -P "$FAKE"
try 5 "TLS, nieistniejacy login"         odmowa    -h "$HOST" -p "$PT" --cafile "$CAFILE" -u "nie-ma-$$" -P "$FAKE"
try 6 "TLS, poprawne dane (kontrola)"    polaczono -h "$HOST" -p "$PT" --cafile "$CAFILE" -u "$USER_OK" -P "$PASS_OK"

if [ "$fails" = 0 ]; then verdict="T-01 SPELNIONE"; else verdict="T-01 NIESPELNIONE ($fails niezgodnych)"; fi
echo "$verdict"

if [ -n "$OUT" ]; then
    mkdir -p "$OUT"
    {
        echo "nr,proba,oczekiwane,wynik,zgodne,szczegoly"
        # pola w cudzyslowach: opisy prob zawieraja przecinki
        printf '%s' "$rows" | while IFS='|' read -r a b c d e f; do
            printf '%s,"%s",%s,%s,%s,"%s"\n' "$a" "$b" "$c" "$d" "$e" "$(printf '%s' "$f" | tr '"' "'")"
        done
    } >"$OUT/t01.csv"
    {
        echo "# T-01: uwierzytelnianie i szyfrowanie brokera"
        echo
        echo "Broker \`$HOST\`, $NOW, \`tools/analysis/broker_check.sh\`."
        echo
        echo "| Nr | Próba | Oczekiwane | Wynik | Zgodne | Szczegóły |"
        echo "|---|---|---|---|---|---|"
        printf '%s' "$rows" | while IFS='|' read -r a b c d e f; do
            echo "| $a | $b | $c | $d | $e | $f |"
        done
        echo
        echo "**$verdict**"
    } >"$OUT/t01.md"
    echo "zapisano $OUT/t01.csv i $OUT/t01.md"
fi
[ "$fails" = 0 ]
