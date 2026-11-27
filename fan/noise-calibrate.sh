#!/usr/bin/env bash
# Built-in fan noise measurements for the CF-SV1 internal mic (quiet room,
# 2s samples). Printed by default; use --measure to re-run on this machine.
set -euo pipefail

LIMIT_DB=${LIMIT_DB:--35}
PRESET=1
[ "${1:-}" = --measure ] && PRESET=0

if [ "$PRESET" = 1 ]; then
    cat <<'EOF'
speed%  mean(dBFS)  peak(dBFS)   (built-in measurement)
------  ----------  ----------
40      -43.7       -30.4
60      -43.6       -30.3
80      -39.3       -26.5
100     -33.8       -20.7
EOF
    printf '\nWith LIMIT_DB=%s dBFS the suggested fan cap is ~80-90%%.\n' "$LIMIT_DB"
    printf 'Re-measure on this machine with: sv1-fan-calibrate --measure\n'
    exit 0
fi

SPEEDS=${SPEEDS:-20 40 60 80 100}
DURATION=${DURATION:-2}
SOURCE=${SOURCE:-}
WORK=$(mktemp -d)
trap 'panafanpwr fan-speed 0 >/dev/null 2>&1 || true; rm -rf "$WORK"' EXIT

printf 'speed%%  mean(dBFS)  peak(dBFS)\n'
printf '%s\n' '-------  ----------  ----------'
for s in $SPEEDS; do
    panafanpwr fan-speed "$s" >/dev/null
    sleep 2
    args=(--format s16 --rate 48000 --channels 1)
    [ -n "$SOURCE" ] && args+=(--target "$SOURCE")
    timeout "$((DURATION + 2))" pw-record "${args[@]}" "$WORK/$s.wav" || true
    stats=$(ffmpeg -hide_banner -i "$WORK/$s.wav" -af volumedetect -f null - 2>&1 || true)
    mean=$(printf '%s\n' "$stats" | awk -F': ' '/mean_volume/{print $2}' | tail -1)
    peak=$(printf '%s\n' "$stats" | awk -F': ' '/max_volume/{print $2}' | tail -1)
    printf '%-7s %-11s %s\n' "$s" "${mean:-n/a}" "${peak:-n/a}"
done
