#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Validates every systemd unit in the repo without booting it:
#   - systemd-analyze verify on the installed form (@PREFIX@ substituted the
#     same way the spec does), ignoring only "executable not found" because
#     the binaries live in the target image;
#   - .path units point at a unit that exists;
#   - every unit is actually packaged by the spec.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if ! command -v systemd-analyze >/dev/null; then
    echo "SKIP: systemd-analyze not installed"
    exit 77
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/units"

units=()
while IFS= read -r unit; do
    units+=("$unit")
done < <(find "$ROOT" -path "$ROOT/.git" -prune -o -path "$ROOT/build-gnome" -prune -o \
    \( -name '*.service' -o -name '*.path' -o -name '*.socket' \) -print | sort)
test "${#units[@]}" -gt 0

fail=0

# 1) verify the installed form (the spec replaces @PREFIX@ with %{_prefix})
for unit in "${units[@]}"; do
    name="$(basename "$unit")"
    sed 's|@PREFIX@|/usr|g' "$unit" > "$tmp/units/$name"
done
for unit in "$tmp"/units/*; do
    name="$(basename "$unit")"
    out="$(systemd-analyze verify --man=no "$unit" 2>&1 | grep -v 'is not executable' || true)"
    if [ -n "$out" ]; then
        echo "FAIL: $name"
        echo "$out"
        fail=1
    fi
done

# 2) path units must name a unit that exists
for unit in "$tmp"/units/*.path; do
    wanted="$(sed -n 's/^Unit=//p' "$unit" | head -1)"
    if [ -z "$wanted" ] || [ ! -f "$tmp/units/$wanted" ]; then
        echo "FAIL: $(basename "$unit") Unit=$wanted does not exist"
        fail=1
    fi
done

# 3) everything must be packaged by the spec
spec="$ROOT/packaging/bazzite-sv1-tweaks.spec"
for unit in "${units[@]}"; do
    name="$(basename "$unit")"
    if ! grep -q "$name" "$spec"; then
        echo "FAIL: $name is not installed by the spec"
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    exit 1
fi
echo "PASS: systemd units (${#units[@]}) verify and are packaged"
