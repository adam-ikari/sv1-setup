# SPDX-License-Identifier: MIT
# Separate KCM for face unlock; kcmutils_add_qml_kcm bakes this directory's
# ui/ into the plugin.
kcmutils_add_qml_kcm(kcm_sv1face SOURCES src/sv1facekcm.cpp)
target_link_libraries(kcm_sv1face PRIVATE
    Qt6::Core Qt6::Gui Qt6::Quick
    KF6::CoreAddons KF6::ConfigCore KF6::KCMUtils KF6::KCMUtilsQuick
)
