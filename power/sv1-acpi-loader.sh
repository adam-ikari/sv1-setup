#!/bin/bash
# Always rebuild acpi_call for the running kernel, then load it. No stale cache.
set -u
KVER=$(uname -r)
SRC=/usr/share/sv1-acpi-call
DIR=/var/lib/sv1-acpi-call/$KVER
mkdir -p "$DIR"

if grep -q '^acpi_call ' /proc/modules; then exit 0; fi

rm -rf "$DIR/src"
cp -a "$SRC/src" "$DIR/src"
if make -C "/lib/modules/$KVER/build" M="$DIR/src" modules >/dev/null 2>&1; then
    cp "$DIR/src/acpi_call.ko" "$DIR/acpi_call.ko"
elif [ -f "$SRC/prebuilt/$KVER/acpi_call.ko" ]; then
    cp "$SRC/prebuilt/$KVER/acpi_call.ko" "$DIR/acpi_call.ko"
fi

if [ ! -f "$DIR/acpi_call.ko" ]; then
    logger -t sv1-acpi-call "no module source for $KVER"
    exit 0
fi
if ! insmod "$DIR/acpi_call.ko" 2>/dev/null; then
    logger -t sv1-acpi-call "insmod failed for $KVER"
    exit 0
fi
logger -t sv1-acpi-call "loaded for $KVER"
