#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# End to end packaging smoke: take the RPMs from output/, install the GNOME
# subpackage in a clean Fedora container and launch its desktop entry.
# Opt in with SV1_CONTAINER_SMOKE=1 after running image/build.sh rpm.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
image="${SV1_CONTAINER_IMAGE:-registry.fedoraproject.org/fedora:43}"

if [ "${SV1_CONTAINER_SMOKE:-0}" != "1" ]; then
    echo "SKIP: set SV1_CONTAINER_SMOKE=1 to install the RPM in $image"
    exit 77
fi
if ! command -v docker >/dev/null; then
    echo "SKIP: docker not installed"
    exit 77
fi
if ! ls "$ROOT"/output/sv1-setup-gnome-*.rpm >/dev/null 2>&1; then
    echo "SKIP: no sv1-setup-gnome RPM in output/ (run image/build.sh rpm)"
    exit 77
fi

docker run --rm \
    -v "$ROOT/output:/rpms:ro" \
    -v "$ROOT/tests/container:/tests:ro" \
    "$image" /tests/rpm-install-smoke.sh

echo "PASS: installed RPM launches its desktop entry"
