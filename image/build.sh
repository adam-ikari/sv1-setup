#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
#   ./build.sh image   build a complete Bazzite image layer (default)
#   ./build.sh rpm     build only the RPM into ./output/ and install it with
#                      rpm-ostree install (simplest way to get a system layer)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE_IMAGE="${BASE_IMAGE:-ghcr.io/ublue-os/bazzite-dx:stable}"
MODE="${1:-image}"

# stage kernel module + upstream panafanpwr tarball (not committed to git)
"$ROOT/power/build-power.sh"

case "$MODE" in
    image)
        TAG="${TAG:-localhost/sv1-touchpad:latest}"
        echo "Building $TAG from $BASE_IMAGE"
        podman build --build-arg "BASE_IMAGE=$BASE_IMAGE" -t "$TAG" "$ROOT/image"
        echo
        echo "Built $TAG. To deploy it as an image layer:"
        echo "  podman push $TAG <registry>/sv1-touchpad:latest"
        echo "  sudo rpm-ostree rebase ostree-unverified-registry:<registry>/sv1-touchpad:latest"
        ;;
    rpm)
        OUT="$ROOT/output"
        mkdir -p "$OUT"
        echo "Building RPM against $BASE_IMAGE, output: $OUT"
        podman run --rm \
            -v "$ROOT:/src:z" -v "$OUT:/out:z" \
            "$BASE_IMAGE" \
            /src/packaging/build-rpm-in-container.sh /src /out
        echo
        echo "Done. Install into a system layer with:"
        echo "  cd $ROOT && sudo rpm-ostree install ./output/sv1-touchpad-*.rpm"
        ;;
    *)
        echo "usage: $0 [image|rpm]" >&2
        exit 2
        ;;
esac
