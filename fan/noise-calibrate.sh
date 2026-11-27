#!/usr/bin/env bash
# Measure internal-mic noise at several manual fan speeds, then print a table
# and a suggested noise cap. One-off calibration: it does NOT listen to the
# mic continuously and does not change the KDE layout or touchpad settings.
#
# Run in a quiet room. Fan speed overrides last only until the next power
# profile change; this script always releases the override at the end.
set -euo pipefail

SPEEDS=${SPEEDS:-20 40 60 80 100}
DURATION=${DURATION:-3}
SOURCE=${SOURCE:-}          # optional PipeWire source name
LIMIT_DB=${LIMIT_DB:--35}   # mean-volume threshold for the suggestion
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

printf '\nInterpretation: mean_volume around %s dBFS is the noise cap.\n' "$LIMIT_DB"
printf 'To cap the fan permanently, add this under the profile in /etc/panafanpwrd.conf:\n'
printf '  fan_speed = <chosen percent>\n'
printf 'Note: a fixed speed disables the automatic temperature curve.\n'
