#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs every check.  Exit 77 from a script means "skipped on this host", which
# is not a failure.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pass=0
skip=0
fail=0

run() {
    local name="$1"
    shift
    echo "== $name =="
    "$@"
    local rc=$?
    case "$rc" in
    0) pass=$((pass + 1)) ;;
    77) skip=$((skip + 1)); echo "SKIP: $name (opt-in container check or missing host dependency; see tests/README.md)" ;;
    *) fail=$((fail + 1)); echo "FAIL: $name" ;;
    esac
}

run "touchpad daemon" make -C "$ROOT/daemon" check
run "shared settings" make -C "$ROOT/config" check
run "DRY" "$ROOT/tests/check-dry.sh"
run "systemd units" "$ROOT/tests/check-systemd-units.sh"
run "RPM dry run" "$ROOT/tests/check-rpm-dry-run.sh"
run "audio" "$ROOT/tests/smoke-audio.sh"
run "GNOME smoke" "$ROOT/tests/smoke-gnome.sh"
run "GNOME resources" "$ROOT/tests/check-gnome-resources.sh"
run "container GNOME build" "$ROOT/tests/smoke-container-gnome.sh"
run "installed RPM launch" "$ROOT/tests/smoke-rpm-install.sh"
run "installed main RPM" "$ROOT/tests/smoke-rpm-install-main.sh"
run "KConfig compat" "$ROOT/tests/smoke-kconfig-compat.sh"
run "GNOME install" "$ROOT/tests/check-gnome-install.sh"
run "KDE smoke" "$ROOT/tests/smoke-kde.sh"

echo
echo "passed=$pass skipped=$skip failed=$fail"
[ "$fail" -eq 0 ]
