#!/usr/bin/env bash
# The JIS remapper now ships in the bazzite-sv1-tweaks system layer
# (/usr/libexec/sv1-jp106-remap + jp106-remap.service), so no manual install
# into /var/lib is needed. This helper just restarts it after a layer update.
set -euo pipefail
pkexec sh -c 'systemctl daemon-reload && systemctl restart jp106-remap.service'
echo "jp106-remap.service restarted (binary comes from the system layer)"
