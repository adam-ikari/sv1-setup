# SPDX-License-Identifier: MIT
gtk4 = dependency('gtk4', version: '>=4.6')
libadwaita = dependency('libadwaita-1', version: '>=1.1')

executable('sv1-setup-gtk', 'src/main.c',
           dependencies: [gtk4, libadwaita, sv1_settings_dep],
           install: true)

install_data('data/io.github.sv1setup.Sv1Setup.desktop',
             install_dir: get_option('datadir') / 'applications')
install_data('data/io.github.sv1setup.Sv1Setup.svg',
             install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')
