#!/usr/bin/env bash
# Install the SV1 balanced-gaming tuned profile and map PPD "balanced" to it.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
pkexec sh -c "mkdir -p /etc/tuned/profiles/sv1-balanced-gaming && \
  cp '$HERE/sv1-balanced-gaming/tuned.conf' /etc/tuned/profiles/sv1-balanced-gaming/ && \
  cp '$HERE/panafanpwrd.conf' /etc/panafanpwrd.conf && \
  sed -i 's|^balanced=balanced-bazzite\$|balanced=sv1-balanced-gaming|' /etc/tuned/ppd.conf && \
  systemctl restart tuned && \
  systemctl restart panafanpwrd.socket panafanpwrd-ppd.service"
