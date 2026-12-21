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

echo "PASS: GNOME settings page smoke"
