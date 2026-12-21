#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Resource minimality for the GNOME page: no bundled fonts, themes or CSS
# (GNOME supplies them), one self contained icon, and the page still renders
# with a stock theme.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
data="$ROOT/gnome/data"

if find "$data" -type f \( -name '*.ttf' -o -name '*.otf' -o -name '*.woff*' \
    -o -name '*.css' -o -name '*.theme' \) | grep -q .; then
    echo "FAIL: bundled font/theme resource in gnome/data"
    exit 1
fi

icon="$data/io.github.sv1setup.Sv1Setup.svg"
test -f "$icon"
grep -q '^Icon=io.github.sv1setup.Sv1Setup$' "$data/io.github.sv1setup.Sv1Setup.desktop"
if grep -qE 'href=|@font-face|url\(' "$icon"; then
    echo "FAIL: icon references an external resource"
    exit 1
fi

# The application itself is single language (Chinese).  A translated desktop
# entry would advertise a translation that does not exist, so no locale
# suffixes here until the app gets i18n.
if grep -qE '^(Name|Comment|GenericName|Keywords)\[' "$data/io.github.sv1setup.Sv1Setup.desktop"; then
    echo "FAIL: desktop entry has locale suffixes but the app has no i18n"
    exit 1
fi

# Render with a stock theme that is not the default, so a hidden dependency
# on a shipped theme would show up.
if pkg-config --exists gtk4 libadwaita-1 && command -v Xvfb >/dev/null \
    && [ -x "$ROOT/build-gnome/gnome/sv1-setup-gtk" ]; then
    tmp="$(mktemp -d)"
    trap 'rm -rf "$tmp"' EXIT
    XDG_CONFIG_HOME="$tmp" GTK_THEME=HighContrast \
        xvfb-run -a "$ROOT/build-gnome/gnome/sv1-setup-gtk" --smoke-test
else
    echo "note: GTK build not available, static checks only"
fi

echo "PASS: GNOME resources (no bundled fonts/themes, stock theme launch)"
