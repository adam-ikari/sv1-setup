#!/usr/bin/env bash
# Reinstall the state-driven lid/power decision scripts after a base image
# upgrade resets /usr/local/bin. No policy is hardcoded here.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "cp '$HERE/bazzite-power/bazzite-power-state' /usr/local/bin/ && \
              cp '$HERE/bazzite-power/sync-kde-to-logind' /usr/local/bin/ && \
              chmod 755 /usr/local/bin/bazzite-power-state /usr/local/bin/sync-kde-to-logind && \
              semanage fcontext -a -t modules_object_t '/var/lib/sv1-acpi-call/.*\.ko' 2>/dev/null || \
                semanage fcontext -m -t modules_object_t '/var/lib/sv1-acpi-call/.*\.ko'; \
              semanage fcontext -a -t bin_t '/var/lib/sv1-acpi-call/loader\.sh' 2>/dev/null || \
                semanage fcontext -m -t bin_t '/var/lib/sv1-acpi-call/loader\.sh'; \
              restorecon -RF /var/lib/sv1-acpi-call; \
              rm -f /var/lib/bazzite-power/state && \
              /usr/local/bin/sync-kde-to-logind"
