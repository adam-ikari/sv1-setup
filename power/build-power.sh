#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Stage the SV1 CPU/fan power management stack for packaging:
#   - acpi_call kernel module, built for the running kernel (host headers)
#   - panafanpwr v0.4 (GPL-3.0, sourcehut) fetched at build time
# The panafanpwr source is NOT stored in this repository, per upstream's
# "Please don't upload my code to GitHub" request.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
WORK="${TMPDIR:-/tmp}/sv1-power-build"
STAGE="$HERE/stage"
VERSION=0.4
KVER=$(uname -r)

mkdir -p "$WORK" "$STAGE"

# 1. acpi_call module (built against the exact kernel headers on this host)
if [ ! -f "$HERE/acpi_call.ko" ]; then
    if [ ! -d "$WORK/acpi_call/.git" ]; then
        git clone -q --depth 1 https://github.com/nix-community/acpi_call.git "$WORK/acpi_call"
    fi
    make -C "/lib/modules/$KVER/build" M="$WORK/acpi_call" modules >/dev/null
    cp "$WORK/acpi_call/acpi_call.ko" "$HERE/acpi_call.ko"
fi

# 2. panafanpwr upstream tarball
if [ ! -f "$WORK/panafanpwr.tar.gz" ]; then
    curl -fsSL "https://git.sr.ht/~szern/panafanpwr/archive/v$VERSION.tar.gz" \
        -o "$WORK/panafanpwr.tar.gz"
fi
rm -rf "$WORK/panafanpwr"
mkdir -p "$WORK/panafanpwr"
tar -C "$WORK/panafanpwr" --strip-components=1 -xzf "$WORK/panafanpwr.tar.gz"

# 3. assemble the staged files installed by the RPM
rm -rf "$STAGE"
mkdir -p "$STAGE/usr/lib/modules/$KVER/extra" \
         "$STAGE/usr/lib/systemd/system" \
         "$STAGE/usr/libexec/sv1-power" \
         "$STAGE/usr/bin" \
         "$STAGE/etc/modules-load.d"

install -m0644 "$HERE/acpi_call.ko" "$STAGE/usr/lib/modules/$KVER/extra/acpi_call.ko"
echo acpi_call > "$STAGE/etc/modules-load.d/acpi_call.conf"

for f in "$WORK"/panafanpwr/src/*.py; do
    install -m0644 "$f" "$STAGE/usr/libexec/sv1-power/$(basename "$f")"
done
for name in panafanpwr panafanpwrd; do
    cat > "$STAGE/usr/bin/$name" <<EOF
#!/bin/sh
exec /usr/bin/python3 /usr/libexec/sv1-power/$name.py "\$@"
EOF
    chmod 0755 "$STAGE/usr/bin/$name"
done

for unit in panafanpwrd.socket panafanpwrd-ppd.service panafanpwrd-resume.service; do
    sed 's|@PREFIX@|/usr|g' "$WORK/panafanpwr/systemd/$unit" > "$STAGE/usr/lib/systemd/system/$unit"
done
install -m0644 "$WORK/panafanpwr/conf/panafanpwrd.conf" "$STAGE/etc/panafanpwrd.conf"

mkdir -p "$STAGE/usr/lib/systemd/system"/{multi-user.target.wants,sockets.target.wants,sleep.target.wants}
ln -s ../panafanpwrd-ppd.service "$STAGE/usr/lib/systemd/system/multi-user.target.wants/panafanpwrd-ppd.service"
ln -s ../panafanpwrd.socket "$STAGE/usr/lib/systemd/system/sockets.target.wants/panafanpwrd.socket"
ln -s ../panafanpwrd-resume.service "$STAGE/usr/lib/systemd/system/sleep.target.wants/panafanpwrd-resume.service"

tar -C "$STAGE" -czf "$HERE/stage.tar.gz" .
echo "staged $HERE/stage.tar.gz for kernel $KVER"
