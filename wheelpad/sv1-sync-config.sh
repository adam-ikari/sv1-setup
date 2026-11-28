#!/usr/bin/env bash
# Translate the KDE KCM settings into wheelpad-go's TOML config.
# Triggered by a systemd user path unit. Optimized to fork at most one awk and
# one sed, and to avoid restarting the daemon or rewriting files when nothing
# actually changed.
set -euo pipefail

RC="$HOME/.config/sv1touchpadrc"
TOML="$HOME/.config/wheelpad/config.toml"
FLAG=/tmp/sv1-jp106-flag

[ -f "$RC" ] || exit 0

# One awk pass extracts every key and computes the derived values. Only
# sanitized numeric/boolean values are emitted, then read with a builtin.
IFS=' ' read -r S D V J RAD SPEED < <(awk '
/^Sensitivity=/      { s = $0; sub(/^[^=]*=/, "", s); s += 0; fs = 1 }
/^TwoFingerDrag=/    { d = $0; sub(/^[^=]*=/, "", d); fd = 1 }
/^DragSpeed=/        { v = $0; sub(/^[^=]*=/, "", v); v += 0; fv = 1 }
/^Jp106Keyboard=/    { j = $0; sub(/^[^=]*=/, "", j); fj = 1 }
END {
    if (!fs) s = 55; if (s < 0) s = 0; if (s > 100) s = 100
    if (!fd || (d != "true" && d != "false")) d = "true"
    if (!fv) v = 50; if (v < 0) v = 0
    if (!fj || (j != "true" && j != "false")) j = "false"
    rad = (30 - 0.26 * s) * 3.141592653589793 / 180
    speed = v / 50; if (speed < 0.2) speed = 0.2
    printf "%d %s %d %s %.3f %.2f\n", s, d, v, j, rad, speed
}' "$RC")

changed=0
if [ -f "$TOML" ]; then
    OLD=$(<"$TOML")
    NEW=$(sed -E \
        -e "s/^sensitivity[[:space:]]*=.*/sensitivity = $RAD/" \
        -e "s/^two_finger_drag[[:space:]]*=.*/two_finger_drag = $D/" \
        -e "/^drag_speed[[:space:]]*=/s/.*/drag_speed = $SPEED/" \
        <<< "$OLD")
    if [[ $'\n'"$OLD" != *$'\ndrag_speed'* ]]; then
        NEW=$(sed -E "/^two_finger_drag/a drag_speed = $SPEED" <<< "$NEW")
    fi
    if [ "$NEW" != "$OLD" ]; then
        printf '%s\n' "$NEW" > "$TOML"
        changed=1
    fi
else
    mkdir -p "$(dirname "$TOML")"
    cat > "$TOML" <<TOML_EOF
[device]
name = "Synaptics TM3562-003"

[wheelpad]
center_x = 264
center_y = 264
deadzone = 195
sensitivity = $RAD
hires_step = 60
natural_scroll = false

[speed]
thresholds = [
  { velocity = 8.0, multiplier = 4 },
  { velocity = 4.0, multiplier = 3 },
  { velocity = 2.0, multiplier = 2 },
]

[inertia]
enabled = true
friction = 0.85
min_velocity = 0.5
interval = 0.016

[gesture]
two_finger_drag = $D
drag_speed = $SPEED
TOML_EOF
    changed=1
fi

# Restart only when the wheelpad config actually changed.
[ "$changed" -eq 1 ] && systemctl --user restart wheelpad.service

# Ask the root path unit to apply the internal-keyboard JP106 remap, but only
# when the flag value really differs — every write triggers a systemd unit.
if [ ! -f "$FLAG" ] || [ "$(<"$FLAG")" != "$J" ]; then
    printf '%s\n' "$J" > "$FLAG"
fi
