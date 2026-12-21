# SPDX-License-Identifier: MIT
config_inc = include_directories('.')
sv1_settings_lib = static_library('sv1-settings', 'sv1-settings.c',
                                  include_directories: config_inc)
sv1_settings_dep = declare_dependency(link_with: sv1_settings_lib,
                                      include_directories: config_inc)
