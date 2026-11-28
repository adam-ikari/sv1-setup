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
    golang
)

dnf --setopt=zchunk=False clean all || true
dnf --setopt=zchunk=False --disablerepo=fedora-cisco-openh264 install -y --setopt=install_weak_deps=False "${DEPS[@]}"

rm -rf /tmp/rpmbuild "/tmp/$NAME-$VERSION"
mkdir -p /tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
cp -a "$SRC" "/tmp/$NAME-$VERSION"
rm -rf "/tmp/$NAME-$VERSION/go/bin"

# Build the Go helpers from source so no prebuilt binaries live in git.
mkdir -p "/tmp/$NAME-$VERSION/go/bin"
(cd "/tmp/$NAME-$VERSION/go" && \
    CGO_ENABLED=0 go build -trimpath -o bin/sv1-fan-curve ./cmd/sv1-fan-curve && \
    CGO_ENABLED=0 go build -trimpath -o bin/sv1-sync-config ./cmd/sv1-sync-config && \
    CGO_ENABLED=0 go build -trimpath -o bin/sv1-autobrightness ./cmd/sv1-autobrightness)

tar -C /tmp -czf "/tmp/rpmbuild/SOURCES/$NAME-$VERSION.tar.gz" "$NAME-$VERSION"

rpmbuild -bb --define "_topdir /tmp/rpmbuild" "$SRC/packaging/bazzite-sv1-tweaks.spec"

mkdir -p "$OUT"
find /tmp/rpmbuild/RPMS -name "bazzite-sv1-tweaks-*.rpm" ! -name "*debug*" -exec cp -v {} "$OUT"/ \;
