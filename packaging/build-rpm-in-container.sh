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
)

dnf --setopt=zchunk=False clean all || true
dnf --setopt=zchunk=False --disablerepo=fedora-cisco-openh264 install -y --setopt=install_weak_deps=False "${DEPS[@]}"

rm -rf /tmp/rpmbuild "/tmp/$NAME-$VERSION"
mkdir -p /tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
cp -a "$SRC" "/tmp/$NAME-$VERSION"
# Build all self-developed runtime helpers from Rust source so no prebuilt
# ELF files are committed to git.
rm -rf "/tmp/$NAME-$VERSION/runtime/bin" /tmp/sv1-rust-target
mkdir -p "/tmp/$NAME-$VERSION/runtime/bin"
(cd "/tmp/$NAME-$VERSION/runtime" && \
    CARGO_TARGET_DIR=/tmp/sv1-rust-target cargo build --release --locked)
for bin in sv1-fan-curve sv1-sync-config jp106-remap sv1-keyboard-layout \
           bazzite-power-state sync-kde-to-logind sv1-easyeffects-launcher; do
    install -m0755 "/tmp/sv1-rust-target/release/$bin" \
        "/tmp/$NAME-$VERSION/runtime/bin/$bin"
done

tar -C /tmp -czf "/tmp/rpmbuild/SOURCES/$NAME-$VERSION.tar.gz" "$NAME-$VERSION"

rpmbuild -bb --define "_topdir /tmp/rpmbuild" "$SRC/packaging/bazzite-sv1-tweaks.spec"

mkdir -p "$OUT"
find /tmp/rpmbuild/RPMS -name "bazzite-sv1-tweaks-*.rpm" ! -name "*debug*" -exec cp -v {} "$OUT"/ \;
