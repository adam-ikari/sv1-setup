#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Build the RPM inside the *target* distribution, so the Qt/KF6 ABI always
# matches the image it will be installed into.
set -euxo pipefail

SRC=${1:-/src}
OUT=${2:-/out}
VERSION=1.0.0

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
)

dnf --setopt=zchunk=False clean all || true
dnf --setopt=zchunk=False install -y --setopt=install_weak_deps=False "${DEPS[@]}"

rm -rf /tmp/rpmbuild "/tmp/sv1-touchpad-$VERSION"
mkdir -p /tmp/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
cp -a "$SRC" "/tmp/sv1-touchpad-$VERSION"
tar -C /tmp -czf "/tmp/rpmbuild/SOURCES/sv1-touchpad-$VERSION.tar.gz" "sv1-touchpad-$VERSION"
cp -v "$SRC/power/stage.tar.gz" /tmp/rpmbuild/SOURCES/sv1-power-stage.tar.gz

rpmbuild -bb --define "_topdir /tmp/rpmbuild" "$SRC/packaging/sv1-touchpad.spec"

mkdir -p "$OUT"
find /tmp/rpmbuild/RPMS -name "sv1-touchpad-*.rpm" ! -name "*debug*" -exec cp -v {} "$OUT"/ \;
