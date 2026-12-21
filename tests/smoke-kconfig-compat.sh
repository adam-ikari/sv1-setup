#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Cross desktop persistence: the KDE KCM writes with KConfig, the GNOME page
# writes with sv1-settings.  Each must read what the other wrote.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [ "${SV1_CONTAINER_SMOKE:-0}" != "1" ]; then
    echo "SKIP: set SV1_CONTAINER_SMOKE=1 to run the KConfig round trip"
    exit 77
fi
if ! command -v docker >/dev/null; then
    echo "SKIP: docker not installed"
    exit 77
fi

image="${SV1_CONTAINER_IMAGE:-registry.fedoraproject.org/fedora:43}"
docker run --rm -v "$ROOT:/src:ro" -v "$ROOT/tests/container:/tests:ro" \
    "$image" /tests/kconfig-compat.sh

echo "PASS: KConfig compatibility"
