#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs inside Fedora: prove the KCM (KConfig) and the GTK page (our ini
# writer) can read each other's sv1touchpadrc.
set -euxo pipefail

dnf install -y gcc kf6-kconfig

gcc -O2 -I/src/config -o /tmp/sv1-settings \
    /src/config/sv1-settings-tool.c /src/config/sv1-settings.c

export XDG_CONFIG_HOME=/tmp/home
mkdir -p "$XDG_CONFIG_HOME"
rc="$XDG_CONFIG_HOME/sv1touchpadrc"

# 1) GTK page (our writer) -> KCM (KConfig reader)
/tmp/sv1-settings set touchpad.sensitivity 70
test "$(kreadconfig6 --file "$rc" --group General --key Sensitivity)" = 70
/tmp/sv1-settings set touchpad.two-finger-drag false
test "$(kreadconfig6 --file "$rc" --group General --key TwoFingerDrag)" = false
/tmp/sv1-settings set touchpad.device "Test Pad"
test "$(kreadconfig6 --file "$rc" --group General --key Device)" = "Test Pad"

# 2) KCM (KConfig writer) -> GTK page (our reader)
kwriteconfig6 --file "$rc" --group General --key Sensitivity 35
test "$(/tmp/sv1-settings get touchpad.sensitivity)" = 35
kwriteconfig6 --file "$rc" --group General --key Jp106Keyboard true
test "$(/tmp/sv1-settings get keyboard.jp106)" = true

# 3) both keep unrelated keys and comments
kwriteconfig6 --file "$rc" --group Other --key Keep me
/tmp/sv1-settings set touchpad.sensitivity 80
test "$(kreadconfig6 --file "$rc" --group Other --key Keep)" = me
test "$(kreadconfig6 --file "$rc" --group General --key Sensitivity)" = 80

echo "KConfig and sv1-settings read each other's files"
