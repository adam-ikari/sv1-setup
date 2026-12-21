#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Checks the sv1-setup-gnome subpackage without building the RPM: install the
# GNOME app into a throw away DESTDIR with the same prefix the spec uses, then
# make sure every path in the spec's %files -n sv1-setup-gnome section exists.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if ! pkg-config --exists gtk4 libadwaita-1; then
    echo "SKIP: gtk4/libadwaita-1 development files not installed"
    exit 77
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

meson setup "$tmp/build" "$ROOT" --prefix=/usr --buildtype=release >/dev/null
meson compile -C "$tmp/build" >/dev/null
DESTDIR="$tmp/dest" meson install -C "$tmp/build" --no-rebuild >/dev/null

spec="$ROOT/packaging/bazzite-sv1-tweaks.spec"
section="$(sed -n '/^%files -n sv1-setup-gnome$/,/^%post$/p' "$spec")"
test -n "$section"

declare -A prefixes=(
    ["%{_bindir}"]="$tmp/dest/usr/bin"
    ["%{_datadir}"]="$tmp/dest/usr/share"
)
count=0
while IFS= read -r line; do
    case "$line" in
    %\{*) ;;
    *) continue ;;
    esac
    path="$line"
    for macro in "${!prefixes[@]}"; do
        path="${path/"$macro"/${prefixes[$macro]}}"
    done
    if [ ! -e "$path" ]; then
        echo "FAIL: spec lists $line but meson install did not create it"
        exit 1
    fi
    count=$((count + 1))
done <<<"$section"

echo "PASS: sv1-setup-gnome subpackage paths ($count) match meson install"
