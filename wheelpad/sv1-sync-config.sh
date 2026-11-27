#!/usr/bin/env bash
# Translate the KDE KCM sensitivity setting into wheelpad-go's TOML config
# and restart the daemon. Triggered by a systemd user path unit.
set -euo pipefail

RC="$HOME/.config/sv1touchpadrc"
TOML="$HOME/.config/wheelpad/config.toml"

[ -f "$RC" ] || exit 0
S=$(sed -n 's/^Sensitivity=\([0-9][0-9]*\).*/\1/p' "$RC" | tail -1)
[ -n "$S" ] || S=55
# 0..100 -> 30..4 degrees per notch, expressed in radians
RAD=$(awk -v s="$S" 'BEGIN { printf "%.3f", (30 - 0.26 * s) * 3.141592653589793 / 180 }')

D=$(sed -n 's/^TwoFingerDrag=\(true\|false\).*/\1/p' "$RC" | tail -1)
[ -n "$D" ] || D=true
V=$(sed -n 's/^DragSpeed=\([0-9][0-9]*\).*/\1/p' "$RC" | tail -1)
[ -n "$V" ] || V=50
SPEED=$(awk -v v="$V" 'BEGIN { s = v / 50; if (s < 0.2) s = 0.2; printf "%.2f", s }')

if [ -f "$TOML" ]; then
    sed -i -E "s/^sensitivity[[:space:]]*=.*/sensitivity = $RAD/" "$TOML"
    if grep -q '^\[gesture\]' "$TOML"; then
        sed -i -E "s/^two_finger_drag[[:space:]]*=.*/two_finger_drag = $D/" "$TOML"
        if grep -q '^drag_speed' "$TOML"; then
            sed -i -E "s/^drag_speed[[:space:]]*=.*/drag_speed = $SPEED/" "$TOML"
        else
            sed -i -E "/^two_finger_drag/a drag_speed = $SPEED" "$TOML"
        fi
    else
        printf '\n[gesture]\ntwo_finger_drag = %s\ndrag_speed = %s\n' "$D" "$SPEED" >> "$TOML"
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
fi

systemctl --user restart wheelpad.service

# Ask the root path unit to apply the internal-keyboard JP106 remap
D=$(sed -n 's/^Jp106Keyboard=\(true\|false\).*/\1/p' "$RC" | tail -1)
[ -n "$D" ] || D=false
printf '%s\n' "$D" > /tmp/sv1-jp106-flag
