#!/usr/bin/env bash
# Reinstall the state-driven lid/power decision scripts after a base image
# upgrade resets /usr/local/bin. No policy is hardcoded here.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "cp '$HERE/bazzite-power/bazzite-power-state' /usr/local/bin/ && \
              cp '$HERE/bazzite-power/sync-kde-to-logind' /usr/local/bin/ && \
              chmod 755 /usr/local/bin/bazzite-power-state /usr/local/bin/sync-kde-to-logind && \
              rm -f /var/lib/bazzite-power/state && \
              /usr/local/bin/sync-kde-to-logind"
