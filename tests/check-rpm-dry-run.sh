#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Packaging dry run without the Bazzite container: build the same source
# tarball the container build uses, run %prep and check that the unpacked
# tree contains what the spec builds.  %build needs KF6, so it is not run.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if ! command -v rpmbuild >/dev/null || ! command -v rpmspec >/dev/null; then
    echo "SKIP: rpmbuild/rpmspec not installed"
    exit 77
fi

name=bazzite-sv1-tweaks
version=1.0.0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/rpmbuild"/{BUILD,BUILDROOT,RPMS,SOURCES,SPECS,SRPMS}

# Same tree the container script copies, without VCS metadata and build output.
mkdir -p "$tmp/stage"
tar -C "$ROOT" --exclude=.git --exclude=build-gnome --exclude=output -cf - . |
    tar -C "$tmp/stage" -xf -
mv "$tmp/stage" "$tmp/$name-$version"
tar -C "$tmp" -czf "$tmp/rpmbuild/SOURCES/$name-$version.tar.gz" "$name-$version"

log="$tmp/rpmbuild.log"
if ! rpmbuild -bp --nodeps --define "_topdir $tmp/rpmbuild" \
    "$ROOT/packaging/$name.spec" >"$log" 2>&1; then
    cat "$log"
    exit 1
fi

tree="$tmp/rpmbuild/BUILD/$name-$version"
for file in meson.build gnome/src/main.c config/sv1-settings.c \
    kcm/CMakeLists.txt audio/PLAN-driver-vs-easyeffects.md; do
    if [ ! -f "$tree/$file" ]; then
        echo "FAIL: %prep did not unpack $file"
        exit 1
    fi
done

packages="$(rpmspec -q --qf '%{name}\n' "$ROOT/packaging/$name.spec")"
for package in "$name" sv1-setup-gnome; do
    if ! grep -qx "$package" <<<"$packages"; then
        echo "FAIL: spec does not define $package"
        exit 1
    fi
done

echo "PASS: RPM dry run (source tarball, %prep, package names)"
