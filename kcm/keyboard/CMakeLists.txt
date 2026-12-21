# SPDX-License-Identifier: MIT
# Separate KCM for the internal keyboard; kcmutils_add_qml_kcm bakes this
# directory's ui/ into the plugin.
kcmutils_add_qml_kcm(kcm_sv1keyboard SOURCES src/sv1keyboardkcm.cpp)
target_link_libraries(kcm_sv1keyboard PRIVATE
    sv1-settings
    Qt6::Core Qt6::Gui Qt6::Quick
    KF6::CoreAddons KF6::ConfigCore KF6::KCMUtils KF6::KCMUtilsQuick
)
