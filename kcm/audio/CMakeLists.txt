# SPDX-License-Identifier: MIT
kcmutils_add_qml_kcm(kcm_sv1audio SOURCES src/sv1audiokcm.cpp)
target_link_libraries(kcm_sv1audio PRIVATE
    sv1-settings
    Qt6::Core Qt6::Gui Qt6::Quick
    KF6::CoreAddons KF6::ConfigCore KF6::KCMUtils KF6::KCMUtilsQuick
)
