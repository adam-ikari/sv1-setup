#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs inside the Fedora container: install the main package and check its
# payload, %post PAM edit and the removal of the dead sv1-touchpad unit.
set -euxo pipefail

dnf install -y sudo
dnf install -y /rpms/bazzite-sv1-tweaks-*.rpm

rpm -q bazzite-sv1-tweaks
rpm -V bazzite-sv1-tweaks

# the dead unit is gone since release 32
test ! -e /usr/lib/systemd/user/sv1-touchpad.service
test -e /usr/lib/systemd/user/wheelpad.service
test -e /usr/lib/systemd/user/sv1-config-sync.path
test -e /usr/lib/systemd/user/sv1-audio.path
test -e /usr/lib/systemd/user/sv1-audio-route.path
test -x /usr/bin/sv1-audio-route
test -x /usr/libexec/sv1-settings
test -x /usr/libexec/sv1-audio-notify
test -f /usr/lib/udev/rules.d/90-sv1-audio.rules
test -f /usr/share/wireplumber/wireplumber.conf.d/51-sv1-speaker-eq.conf
test -x /usr/bin/sv1-wheelpad
test -x /usr/bin/sv1-sync-config

# %post added face-auth to the sudo PAM stack and pinned the model paths
grep -q 'pam_exec.so quiet /usr/bin/face-auth' /etc/pam.d/sudo
grep -q '^model_path' /etc/face-auth.toml

echo "main package installed and its scriptlets ran"
