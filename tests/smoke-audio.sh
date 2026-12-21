#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Audio driver smoke: route decision tests, filter graph structure, the udev
# route notifier and the absence of the EasyEffects pieces.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Route decisions and the exact pw-metadata arguments.
cargo test --manifest-path "$ROOT/runtime/Cargo.toml" -p sv1-audio-route

# The switch is defined once, in the shared settings table.
make -s -C "$ROOT/config" check

conf="$ROOT/audio/sv1-speaker-eq.conf"
grep -q 'filter.smart = true' "$conf"
# Off until the route gate proves the speaker is active.
grep -q 'filter.smart.disabled = true' "$conf"
for label in bq_highpass bq_lowshelf bq_peaking clamp; do
    grep -q "label = $label" "$conf"
done

# The udev notifier drops one trigger per logged in user, nothing else.
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/user/1000" "$tmp/user/1001"
SV1_RUN_ROOT="$tmp" "$ROOT/audio/sv1-audio-notify"
test -f "$tmp/user/1000/sv1-audio/route-changed"
test -f "$tmp/user/1001/sv1-audio/route-changed"

# EasyEffects is gone, not just disabled.
for path in audio/SV1-Internal-Speakers.json audio/sv1-easyeffects.service \
    runtime/easyeffects-launcher; do
    if [ -e "$ROOT/$path" ]; then
        echo "FAIL: $path still exists"
        exit 1
    fi
done
if grep -q 'Requires:.*easyeffects' "$ROOT/packaging/bazzite-sv1-tweaks.spec"; then
    echo "FAIL: spec still requires easyeffects"
    exit 1
fi
if grep -q 'sv1-easyeffects' "$ROOT/packaging/bazzite-sv1-tweaks.spec" \
    "$ROOT/packaging/build-rpm-in-container.sh"; then
    echo "FAIL: build still references sv1-easyeffects"
    exit 1
fi

echo "PASS: audio driver smoke"
