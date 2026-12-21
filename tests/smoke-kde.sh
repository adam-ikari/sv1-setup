#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# KDE side smoke test.  The KCM itself needs Qt6/KF6; on a host without them
# this still checks the contract it shares with the GNOME page and the daemon
# (same file, same keys, same ranges) and reports SKIP for the compile.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

make -C "$ROOT/config" check
make -C "$ROOT/daemon" all >/dev/null

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

printf '[General]\nSensitivity=77\nRingInner=40\nJp106Keyboard=true\n' > "$tmp/sv1touchpadrc"
out="$(XDG_CONFIG_HOME="$tmp" "$ROOT/daemon/sv1-touchpad" --dump-config)"
grep -q '^sensitivity=77$' <<<"$out"
grep -q '^ring_inner=40$' <<<"$out"

# The daemon clamps through the shared schema instead of its own literals.
printf '[General]\nSensitivity=500\nRingInner=5\n' > "$tmp/sv1touchpadrc"
out="$(XDG_CONFIG_HOME="$tmp" "$ROOT/daemon/sv1-touchpad" --dump-config)"
grep -q '^sensitivity=100$' <<<"$out"
grep -q '^ring_inner=30$' <<<"$out"

if pkg-config --exists Qt6Core 2>/dev/null; then
    cmake -S "$ROOT/kcm" -B "$ROOT/kcm-build" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$ROOT/kcm-build" -j"$(nproc)"
    echo "PASS: KDE KCM build"
    exit 0
fi

# No Qt6 here, but the container build may already have produced the RPM.
# Then verify the KCM artifacts instead of skipping the whole desktop side.
rpm_file="$(ls "$ROOT"/output/bazzite-sv1-tweaks-*.rpm 2>/dev/null | head -1 || true)"
if [ -n "$rpm_file" ] && command -v rpm >/dev/null; then
    payload="$(rpm -qpl "$rpm_file")"
    for file in kcm_sv1touchpad.so kcm_sv1keyboard.so kcm_sv1audio.so kcm_sv1face.so \
        kcm_sv1touchpad.desktop; do
        if ! grep -q "$file" <<<"$payload"; then
            echo "FAIL: $file missing from $(basename "$rpm_file")"
            exit 1
        fi
    done
    echo "PASS: KDE KCM artifacts present in $(basename "$rpm_file") (compiled by the container build)"
    exit 0
fi

echo "SKIP: Qt6/KF6 development files not installed and no built RPM"
exit 77
