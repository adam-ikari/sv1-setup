# SPDX-License-Identifier: MIT
# Separate KCM for the ambient light sensor; kcmutils_add_qml_kcm bakes this
# directory's ui/ into the plugin.
kcmutils_add_qml_kcm(kcm_sv1brightness SOURCES src/sv1brightnesskcm.cpp)
target_link_libraries(kcm_sv1brightness PRIVATE
    Qt6::Core Qt6::Gui Qt6::Quick
    KF6::CoreAddons KF6::ConfigCore KF6::KCMUtils KF6::KCMUtilsQuick
)
