#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Builds the GNOME page on the target distribution family inside a container.
# Opt in with SV1_CONTAINER_SMOKE=1: it pulls an image and installs packages.
# The full RPM %build also builds KF6, Rust and authFace and belongs in the
# Bazzite build container (image/build.sh rpm).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
image="${SV1_CONTAINER_IMAGE:-fedora:43}"

if [ "${SV1_CONTAINER_SMOKE:-0}" != "1" ]; then
    echo "SKIP: set SV1_CONTAINER_SMOKE=1 to build in $image"
    exit 77
fi
if ! command -v docker >/dev/null; then
    echo "SKIP: docker not installed"
    exit 77
fi

docker run --rm -v "$ROOT:/src:ro" "$image" bash -c '
    set -euxo pipefail
    dnf install -y --setopt=install_weak_deps=False gcc meson gtk4-devel libadwaita-devel
    meson setup /tmp/build /src
    meson compile -C /tmp/build
'

echo "PASS: GNOME page builds in $image"
