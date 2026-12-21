#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# GNOME side smoke test: shared library unit tests, GTK4/Adw build, and a
# headless window construction with an out of range config file.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

make -C "$ROOT/config" check

if ! pkg-config --exists gtk4 libadwaita-1; then
    echo "SKIP: gtk4/libadwaita-1 development files not installed"
    exit 77
fi
if ! command -v Xvfb >/dev/null || ! command -v xvfb-run >/dev/null; then
    echo "SKIP: Xvfb not installed"
    exit 77
fi

if [ ! -d "$ROOT/build-gnome" ]; then
    meson setup "$ROOT/build-gnome" "$ROOT"
fi
meson compile -C "$ROOT/build-gnome"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
# Out of range values must not crash the page and must be shown as clamped.
printf '[General]\nSensitivity=150\nRingInner=10\n' > "$tmp/sv1touchpadrc"

XDG_CONFIG_HOME="$tmp" xvfb-run -a --server-args='-screen 0 800x900x24' \
    "$ROOT/build-gnome/gnome/sv1-setup-gtk" --smoke-test

# Loading must not rewrite the user's file behind their back.
grep -q '^Sensitivity=150$' "$tmp/sv1touchpadrc"
grep -q '^RingInner=10$' "$tmp/sv1touchpadrc"

# The desktop entry is the launch entry on GNOME: install it into a throw
# away prefix and start it through GIO, exactly like the app grid does.
prefix="$(mktemp -d)"
trap 'rm -rf "$tmp" "$prefix"' EXIT
DESTDIR="$prefix" meson install -C "$ROOT/build-gnome" --no-rebuild >/dev/null
desktop="$prefix/usr/local/share/applications/io.github.sv1setup.Sv1Setup.desktop"
test -f "$desktop"
test -x "$prefix/usr/local/bin/sv1-setup-gtk"

xvfb-run -a bash -c '
    export PATH="$1/usr/local/bin:$PATH"
    export SV1_SMOKE_TEST=1
    gio launch "$2"
    seen=0
    for _ in $(seq 1 50); do
        if pgrep -x sv1-setup-gtk >/dev/null; then seen=1; fi
        if [ "$seen" -eq 1 ] && ! pgrep -x sv1-setup-gtk >/dev/null; then exit 0; fi
        sleep 0.1
    done
    exit 1
' _ "$prefix" "$desktop"

# Widget level test: toggles and spins must write the shared config files,
# undo must restore, an out of range value must be flagged and not written.
selftest_dir="$(mktemp -d)"
trap 'rm -rf "$tmp" "$prefix" "$selftest_dir"' EXIT
XDG_CONFIG_HOME="$selftest_dir" xvfb-run -a --server-args='-screen 0 800x900x24' \
    "$ROOT/build-gnome/gnome/sv1-setup-gtk" --self-test

echo "PASS: GNOME settings page smoke (window + desktop entry launch + widgets)"
