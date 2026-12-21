#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Build the RPM inside the *target* distribution, so the Qt/KF6 ABI always
# matches the image it will be installed into.
set -euxo pipefail

SRC=${1:-/src}
OUT=${2:-/out}
VERSION=1.0.0
NAME=bazzite-sv1-tweaks

# Persistent cargo cache: crates are fetched once into .cache/cargo on the host
# and reused by every RPM build, so builds do not stall on crates.io.
export CARGO_HOME=/build-cache/cargo
export CARGO_REGISTRIES_CRATES_IO_INDEX=sparse+https://rsproxy.cn/index/
export CARGO_REGISTRIES_CRATES_IO_PROTOCOL=sparse
export CARGO_HTTP_LOW_SPEED_LIMIT=0
export CARGO_HTTP_TIMEOUT=600
mkdir -p "$CARGO_HOME"

DEPS=(
    rpm-build
    gcc
    make
    cmake
    extra-cmake-modules
    qt6-qtbase-devel
    qt6-qtdeclarative-devel
    kf6-kcoreaddons-devel
    kf6-kconfig-devel
    kf6-kcmutils-devel
    kf6-ki18n-devel
    gcc-c++
    cargo
    rust
    unzip
    curl
    gtk4-devel
    libadwaita-devel
    meson
)

DNF_CACHE=/build-cache/libdnf5
mkdir -p "$DNF_CACHE"
dnf --setopt=cachedir="$DNF_CACHE" --setopt=keepcache=True --setopt=zchunk=False \
    makecache || true
dnf --setopt=cachedir="$DNF_CACHE" --setopt=keepcache=True --setopt=zchunk=False \
    --disablerepo=fedora-cisco-openh264 install -y --setopt=install_weak_deps=False "${DEPS[@]}"

rm -rf /tmp/rpmbuild "/tmp/$NAME-$VERSION"
mkdir -p /tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
cp -a "$SRC" "/tmp/$NAME-$VERSION"
# Build all self-developed runtime helpers from Rust source so no prebuilt
# ELF files are committed to git. A staged cache in .cache/runtime-bin makes
# repeat builds instant; a clean checkout falls back to compiling here.
rm -rf "/tmp/$NAME-$VERSION/runtime/bin"
mkdir -p "/tmp/$NAME-$VERSION/runtime/bin"
# Key the cache on the Rust sources, not just on the cache existing: a stale
# binary here once shipped the broken jp106-remap build.
RUNTIME_STAMP=$(cd "/tmp/$NAME-$VERSION/runtime" && \
    find . \( -path ./target -o -path ./bin \) -prune -o \
        -type f \( -name '*.rs' -o -name 'Cargo.toml' -o -name 'Cargo.lock' \) -print | \
    sort | xargs sha256sum | sha256sum | cut -d' ' -f1)
if [ -f /build-cache/runtime-bin/sv1-fan-curve ] && \
   [ "$(cat /build-cache/runtime-bin/.stamp 2>/dev/null)" = "$RUNTIME_STAMP" ]; then
    cp -a /build-cache/runtime-bin/. "/tmp/$NAME-$VERSION/runtime/bin/"
else
    rm -rf /tmp/sv1-rust-target
    (cd "/tmp/$NAME-$VERSION/runtime" && \
        CARGO_TARGET_DIR=/tmp/sv1-rust-target cargo build --release --locked)
    for bin in sv1-fan-curve sv1-sync-config jp106-remap sv1-keyboard-layout \
               bazzite-power-state sync-kde-to-logind sv1-easyeffects-launcher; do
        install -m0755 "/tmp/sv1-rust-target/release/$bin" \
            "/tmp/$NAME-$VERSION/runtime/bin/$bin"
    done
    rm -rf /build-cache/runtime-bin
    mkdir -p /build-cache/runtime-bin
    cp -a "/tmp/$NAME-$VERSION/runtime/bin/." /build-cache/runtime-bin/
    printf '%s\n' "$RUNTIME_STAMP" > /build-cache/runtime-bin/.stamp
fi

# authFace (same system layer): build the binaries here and fetch the pinned
# ONNX models with checksum verification, so no large ELF/model blobs live in
# git. The install time never compiles anything.
mkdir -p "/tmp/$NAME-$VERSION/authface/bin" "/tmp/$NAME-$VERSION/authface/models"
if [ -f /build-cache/authface-bin/face-auth ] && \
   [ -f /build-cache/authface-bin/face-auth-gtk ]; then
    cp -a /build-cache/authface-bin/. "/tmp/$NAME-$VERSION/authface/bin/"
else
    rm -rf /tmp/sv1-authface-target
    (cd "/tmp/$NAME-$VERSION/authface" && \
        CARGO_TARGET_DIR=/tmp/sv1-authface-target cargo build --release --locked \
            -p face-auth -p face-enroll -p face-auth-gtk)
    for bin in face-auth face-enroll face-auth-gtk; do
        install -m0755 "/tmp/sv1-authface-target/release/$bin" \
            "/tmp/$NAME-$VERSION/authface/bin/$bin"
    done
    # Write the built binaries back so the next build can skip compilation.
    mkdir -p /build-cache/authface-bin
    cp -a "/tmp/$NAME-$VERSION/authface/bin/." /build-cache/authface-bin/
fi

AF_MODELS="/tmp/$NAME-$VERSION/authface/models"
BIG_MODEL_CACHE="/build-cache/models/w600k_mbf.onnx"
BIG_MODEL="$AF_MODELS/w600k_mbf.onnx"
if [ ! -f "$BIG_MODEL_CACHE" ]; then
    mkdir -p "$(dirname "$BIG_MODEL_CACHE")"
    curl -fsSL --retry 5 --retry-delay 2 --retry-all-errors --connect-timeout 20 \
        -o /tmp/sv1-buffalo_sc.zip \
        https://github.com/deepinsight/insightface/releases/download/v0.7/buffalo_sc.zip
    unzip -oq /tmp/sv1-buffalo_sc.zip w600k_mbf.onnx -d "$(dirname "$BIG_MODEL_CACHE")"
    rm -f /tmp/sv1-buffalo_sc.zip
fi
echo "9cc6e4a75f0e2bf0b1aed94578f144d15175f357bdc05e815e5c4a02b319eb4f  $BIG_MODEL_CACHE" | sha256sum -c -
cp "$BIG_MODEL_CACHE" "$BIG_MODEL"
DETECTOR="$AF_MODELS/version-slim-320.onnx"
if [ ! -f "$DETECTOR" ]; then
    curl -fsSL --retry 5 --retry-delay 2 --retry-all-errors --connect-timeout 20 \
        -o "$DETECTOR" \
        https://raw.githubusercontent.com/Linzaer/Ultra-Light-Fast-Generic-Face-Detector-1MB/0f9ca4a9fc80170fd505168fd1132b837141f7df/models/onnx/version-slim-320.onnx
fi
echo "e9adbd0f920ddcce9368434c4d34d72520dc0c19b526fd44b4ef49bde2c3b1a8  $DETECTOR" | sha256sum -c -

tar -C /tmp -czf "/tmp/rpmbuild/SOURCES/$NAME-$VERSION.tar.gz" "$NAME-$VERSION"

rpmbuild -bb --define "_topdir /tmp/rpmbuild" "$SRC/packaging/bazzite-sv1-tweaks.spec"

mkdir -p "$OUT"
find /tmp/rpmbuild/RPMS \( -name "bazzite-sv1-tweaks-*.rpm" -o -name "sv1-setup-gnome-*.rpm" \) ! -name "*debug*" -exec cp -v {} "$OUT"/ \;
