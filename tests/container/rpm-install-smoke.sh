#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs inside the Fedora container: install the built GNOME subpackage, verify
# its payload and launch it through the packaged desktop entry under Xvfb.
set -euxo pipefail

dnf install -y /rpms/sv1-setup-gnome-*.rpm
dnf install -y xorg-x11-server-Xvfb procps-ng

rpm -q sv1-setup-gnome
rpm -V sv1-setup-gnome
rpm -qpl /rpms/sv1-setup-gnome-*.rpm | grep -q "/usr/share/licenses/sv1-setup-gnome/LICENSE"
test -f /usr/share/applications/io.github.sv1setup.Sv1Setup.desktop
test -x /usr/bin/sv1-setup-gtk

Xvfb :99 -screen 0 800x900x24 &
xvfb_pid=$!
trap 'kill $xvfb_pid 2>/dev/null || true' EXIT
export DISPLAY=:99
sleep 1

export SV1_SMOKE_TEST=1
gio launch /usr/share/applications/io.github.sv1setup.Sv1Setup.desktop

seen=0
for _ in $(seq 1 50); do
    if pgrep -x sv1-setup-gtk >/dev/null; then seen=1; fi
    if [ "$seen" -eq 1 ] && ! pgrep -x sv1-setup-gtk >/dev/null; then
        echo "launched and exited cleanly"
        exit 0
    fi
    sleep 0.1
done
echo "desktop entry did not launch the app" >&2
exit 1
