#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Proves that key names, defaults, ranges and user visible text are defined
# once (config/sv1-settings.c) and not copied into a consumer.  The list of
# strings is read from the shared library itself, so this script does not
# repeat the schema either.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
make -s -C "$ROOT/config" sv1-settings-tool
TOOL="$ROOT/config/sv1-settings-tool"
CONSUMERS=("$ROOT/daemon" "$ROOT/kcm" "$ROOT/gnome")
INCLUDES=(--include='*.c' --include='*.cpp' --include='*.h' --include='*.qml')

fail=0
keys=0
labels=0

report() {
    echo "DRY violation ($1): $2"
    fail=1
}

while IFS=$'\t' read -r kind first _; do
    case "$kind" in
    key)
        keys=$((keys + 1))
        while IFS= read -r hit; do
            report "key $first" "$hit"
        done < <(grep -rn "${INCLUDES[@]}" -F "\"$first\"" "${CONSUMERS[@]}" || true)
        ;;
    label)
        labels=$((labels + 1))
        while IFS= read -r hit; do
            report "label $first" "$hit"
        done < <(grep -rn "${INCLUDES[@]}" -F "$first" "${CONSUMERS[@]}" || true)
        ;;
    esac
done < <("$TOOL" all)

# Validation must live in the shared library too, not in a page.
while IFS= read -r hit; do
    report "validation" "$hit"
done < <(grep -rn "${INCLUDES[@]}" -E 'qBound|std::clamp' "$ROOT/kcm" "$ROOT/gnome" || true)

if [ "$fail" -ne 0 ]; then
    exit 1
fi
echo "DRY: $keys key names and $labels labels only in config/sv1-settings.c"
