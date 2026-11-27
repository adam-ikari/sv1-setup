#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Run once AFTER rebooting into the current system layer: removes the old
# home-directory deployment so everything comes from the system layer.
# Per-user settings (~/.config/sv1touchpadrc, ~/.config/wheelpad/config.toml)
# are kept.
set -euo pipefail

rm -f "$HOME/.local/bin/wheelpad-go" \
      "$HOME/.local/bin/sv1-sync-config.sh" \
      "$HOME/.config/systemd/user/wheelpad.service" \
      "$HOME/.config/systemd/user/sv1-config-sync.service" \
      "$HOME/.config/systemd/user/sv1-config-sync.path" \
      "$HOME/.config/systemd/user/sv1-touchpad.service.d/override.conf"
rmdir "$HOME/.config/systemd/user/wheelpad.service.d" 2>/dev/null || true

systemctl --user daemon-reload
systemctl --user restart wheelpad.service sv1-config-sync.path

echo "cleaned. active: $(systemctl --user is-active wheelpad.service)"
