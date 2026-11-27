#!/usr/bin/env bash
# Install the always-rebuild acpi_call loader and systemd overrides.
# Needed because the RPM's original loader can fail with a stale cached module.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "mkdir -p /var/lib/sv1-acpi-call /etc/systemd/system/sv1-acpi-call.service.d /etc/systemd/system/panafanpwrd-ppd.service.d && \
  cp '$HERE/sv1-acpi-loader.sh' /var/lib/sv1-acpi-call/loader.sh && \
  chmod 755 /var/lib/sv1-acpi-call/loader.sh && \
  cp '$HERE/systemd/sv1-acpi-call.service.d/override.conf' /etc/systemd/system/sv1-acpi-call.service.d/ && \
  cp '$HERE/systemd/panafanpwrd-ppd.service.d/prestart.conf' /etc/systemd/system/panafanpwrd-ppd.service.d/ && \
  (semanage fcontext -a -t bin_t /var/lib/sv1-acpi-call/loader.sh 2>/dev/null || semanage fcontext -m -t bin_t /var/lib/sv1-acpi-call/loader.sh) && \
  restorecon -F /var/lib/sv1-acpi-call/loader.sh && \
  systemctl daemon-reload && \
  systemctl restart sv1-acpi-call.service panafanpwrd.socket panafanpwrd-ppd.service"
