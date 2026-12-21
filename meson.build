# SPDX-License-Identifier: MIT
#
# GNOME/GTK side of sv1-setup.  The KDE KCM is built with CMake (kcm/).
#   meson setup build-gnome
#   meson compile -C build-gnome
#   meson test -C build-gnome

project('sv1-setup', 'c', version: '1.0.0',
        default_options: ['c_std=gnu11', 'warning_level=2'])

subdir('config')
subdir('gnome')
