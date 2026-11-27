#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# LEGACY: the system layer already provides wheelpad-go.  This script is only
# for a standalone setup without the RPM layer.
# Build and install wheelpad-go (MIT) as a user service, plus the bridge that
# lets the KDE KCM control its sensitivity. No root is required: the udev rule
# shipped in the RPM layer grants access to the touchpad.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

GO_VERSION=1.26.3
WHEELPAD_REPO=https://github.com/kuroiko0429/wheelpad-go.git
WORK=${TMPDIR:-/tmp}/sv1-wheelpad-build
GOPROXY=${GOPROXY:-https://goproxy.cn}

echo "== build wheelpad-go =="
mkdir -p "$WORK"
if command -v go >/dev/null 2>&1; then
    GO=$(command -v go)
else
    if [ ! -x "$WORK/go/bin/go" ]; then
        echo "downloading Go $GO_VERSION"
        curl -fsSL -o "$WORK/go.tar.gz" \
            "https://dl.google.com/go/go${GO_VERSION}.linux-amd64.tar.gz"
        mkdir -p "$WORK/go"
        tar -C "$WORK/go" --strip-components=1 -xzf "$WORK/go.tar.gz"
    fi
    GO="$WORK/go/bin/go"
fi

if [ ! -d "$WORK/wheelpad-go/.git" ]; then
    git clone -q "$WHEELPAD_REPO" "$WORK/wheelpad-go"
else
    git -C "$WORK/wheelpad-go" pull -q --ff-only || true
fi

# Add two-finger window dragging (two-finger tap for right click stays intact)
if ! grep -q "handleDrag" "$WORK/wheelpad-go/daemon.go"; then
    git -C "$WORK/wheelpad-go" apply "$SCRIPT_DIR/two-finger-drag.patch"
fi

mkdir -p "$HOME/.local/bin"
GOTOOLCHAIN=local GOPROXY="$GOPROXY" GOPATH="$WORK/gopath" GOCACHE="$WORK/gocache" \
    "$GO" build -C "$WORK/wheelpad-go" -trimpath -o "$HOME/.local/bin/wheelpad-go" .

echo "== configuration =="
mkdir -p "$HOME/.config/wheelpad" "$HOME/.config/systemd/user/wheelpad.service.d"
cat > "$HOME/.config/wheelpad/config.toml" <<'EOF'
[device]
name = "Synaptics TM3562-003"

[wheelpad]
center_x = 264
center_y = 264
deadzone = 195
sensitivity = 0.3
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
EOF

cat > "$HOME/.config/systemd/user/wheelpad.service" <<EOF
[Unit]
Description=Panasonic Let's Note wheelpad (circular scrolling)
After=graphical-session.target
PartOf=graphical-session.target

[Service]
Type=simple
ExecStart=$HOME/.local/bin/wheelpad-go --config $HOME/.config/wheelpad/config.toml
Restart=on-failure
RestartSec=5

[Install]
WantedBy=graphical-session.target
EOF

cat > "$HOME/.local/bin/sv1-sync-config.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
RC="$HOME/.config/sv1touchpadrc"
TOML="$HOME/.config/wheelpad/config.toml"
[ -f "$RC" ] || exit 0
S=$(sed -n 's/^Sensitivity=\([0-9][0-9]*\).*/\1/p' "$RC" | tail -1)
[ -n "$S" ] || S=55
RAD=$(awk -v s="$S" 'BEGIN { printf "%.3f", (30 - 0.26 * s) * 3.141592653589793 / 180 }')
[ -f "$TOML" ] && sed -i -E "s/^sensitivity[[:space:]]*=.*/sensitivity = $RAD/" "$TOML"
systemctl --user restart wheelpad.service
EOF
chmod +x "$HOME/.local/bin/sv1-sync-config.sh"

cat > "$HOME/.config/systemd/user/sv1-config-sync.service" <<'EOF'
[Unit]
Description=Apply KDE ring sensitivity to wheelpad-go

[Service]
Type=oneshot
ExecStart=%h/.local/bin/sv1-sync-config.sh
EOF
cat > "$HOME/.config/systemd/user/sv1-config-sync.path" <<'EOF'
[Unit]
Description=Watch KDE sensitivity setting

[Path]
PathModified=%h/.config/sv1touchpadrc
Unit=sv1-config-sync.service

[Install]
WantedBy=default.target
EOF

echo "== enable services =="
systemctl --user daemon-reload
systemctl --user enable --now wheelpad.service sv1-config-sync.path
systemctl --user mask sv1-touchpad.service 2>/dev/null || true

echo "done: $(systemctl --user is-active wheelpad.service)"
