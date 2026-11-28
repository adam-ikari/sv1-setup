#!/usr/bin/env bash
# Install the profile-aware temperature fan curve.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "mkdir -p /var/lib/sv1-fan-curve && \
  cp '$HERE/sv1-fan-curve' /var/lib/sv1-fan-curve/curve.sh && \
  chmod 755 /var/lib/sv1-fan-curve/curve.sh && \
  cp '$HERE/sv1-fan-curve.conf' /etc/sv1-fan-curve.conf && \
  (semanage fcontext -a -t bin_t '/var/lib/sv1-fan-curve/curve\.sh' 2>/dev/null || semanage fcontext -m -t bin_t '/var/lib/sv1-fan-curve/curve\.sh') && \
  restorecon -F /var/lib/sv1-fan-curve/curve.sh && \
  systemctl daemon-reload && \
  systemctl enable --now sv1-fan-curve.service && \
  systemctl restart panafanpwrd.socket panafanpwrd-ppd.service"
