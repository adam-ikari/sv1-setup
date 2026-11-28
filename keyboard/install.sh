#!/usr/bin/env bash
# Install the JIS keycap remap daemon as a system service.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "mkdir -p /var/lib/sv1-keyboard && \
  cp '$HERE/jp106-remap.bin' /var/lib/sv1-keyboard/jp106-remap && \
  chmod 755 /var/lib/sv1-keyboard/jp106-remap && \
  (semanage fcontext -a -t bin_t '/var/lib/sv1-keyboard/jp106-remap' 2>/dev/null || semanage fcontext -m -t bin_t '/var/lib/sv1-keyboard/jp106-remap') && \
  restorecon -F /var/lib/sv1-keyboard/jp106-remap && \
  sed 's|/usr/bin/jp106-remap|/var/lib/sv1-keyboard/jp106-remap|' '$HERE/jp106-remap.service' > /etc/systemd/system/jp106-remap.service && \
  rm -f /etc/udev/hwdb.d/99-sv1-jp106.hwdb && systemd-hwdb update && \
  systemctl daemon-reload && \
  killall -q jp106-remap 2>/dev/null || true; \
  systemctl enable --now jp106-remap.service"
