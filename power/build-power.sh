#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Stage the SV1 CPU/fan power management stack for packaging. Everything is
# vendored: acpi_call source (power/acpi_call-src) and panafanpwr v0.4
# (power/panafanpwr, GPL-3.0-or-later, see its NOTICE.md). No network needed.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK="${TMPDIR:-/tmp}/sv1-power-build"
STAGE="$HERE/stage"
KVER=$(uname -r)

mkdir -p "$WORK" "$STAGE"

# 1. build acpi_call once for the running kernel (host headers)
if [ ! -f "$HERE/acpi_call.ko" ]; then
    rm -rf "$WORK/acpi_call"
    cp -a "$HERE/acpi_call-src" "$WORK/acpi_call"
    make -C "/lib/modules/$KVER/build" M="$WORK/acpi_call" modules >/dev/null
    cp "$WORK/acpi_call/acpi_call.ko" "$HERE/acpi_call.ko"
fi

# 2. assemble staged files
rm -rf "$STAGE"
mkdir -p "$STAGE/usr/share/sv1-acpi-call/src" \
         "$STAGE/usr/share/sv1-acpi-call/prebuilt/$KVER" \
         "$STAGE/usr/lib/systemd/system/panafanpwrd-ppd.service.d" \
         "$STAGE/usr/lib/systemd/system/multi-user.target.wants" \
         "$STAGE/usr/lib/systemd/system/sockets.target.wants" \
         "$STAGE/usr/lib/systemd/system/sleep.target.wants" \
         "$STAGE/usr/libexec/sv1-power" \
         "$STAGE/usr/bin" \
         "$STAGE/etc"

# kernel module: prebuilt fallback + source + auto-loader for future kernels
cp -a "$HERE/acpi_call-src/." "$STAGE/usr/share/sv1-acpi-call/src/"
install -m0644 "$HERE/acpi_call.ko" \
    "$STAGE/usr/share/sv1-acpi-call/prebuilt/$KVER/acpi_call.ko"
install -m0755 "$HERE/sv1-acpi-call" "$STAGE/usr/bin/sv1-acpi-call"
install -m0644 "$HERE/sv1-acpi-call.service" \
    "$STAGE/usr/lib/systemd/system/sv1-acpi-call.service"
install -m0644 "$HERE/panafanpwrd-ppd.service.d/override.conf" \
    "$STAGE/usr/lib/systemd/system/panafanpwrd-ppd.service.d/override.conf"
ln -s ../sv1-acpi-call.service \
    "$STAGE/usr/lib/systemd/system/multi-user.target.wants/sv1-acpi-call.service"

# panafanpwr (vendored GPL source)
for f in "$HERE/panafanpwr/src/"*.py; do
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
    sed 's|@PREFIX@|/usr|g' "$HERE/panafanpwr/systemd/$unit" \
        > "$STAGE/usr/lib/systemd/system/$unit"
done
install -m0644 "$HERE/panafanpwr/conf/panafanpwrd.conf" "$STAGE/etc/panafanpwrd.conf"
ln -s ../panafanpwrd-ppd.service \
    "$STAGE/usr/lib/systemd/system/multi-user.target.wants/panafanpwrd-ppd.service"
ln -s ../panafanpwrd.socket \
    "$STAGE/usr/lib/systemd/system/sockets.target.wants/panafanpwrd.socket"
ln -s ../panafanpwrd-resume.service \
    "$STAGE/usr/lib/systemd/system/sleep.target.wants/panafanpwrd-resume.service"

tar -C "$STAGE" -czf "$HERE/stage.tar.gz" .
echo "staged $HERE/stage.tar.gz (kernel $KVER, fully offline)"
