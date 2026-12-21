# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)

project(sv1touchpad-kcm VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} ${CMAKE_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Quick)
find_package(KF6 6.0 REQUIRED COMPONENTS CoreAddons Config KCMUtils)

# Shared with the daemon and the GTK page: keys, defaults, ranges, labels.
add_library(sv1-settings STATIC ../config/sv1-settings.c)
target_include_directories(sv1-settings PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../config)
# sv1settingsmap.h is shared by the touchpad, keyboard and audio KCMs.
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)

kcmutils_add_qml_kcm(kcm_sv1touchpad SOURCES src/sv1touchpadkcm.cpp)
target_link_libraries(kcm_sv1touchpad PRIVATE
    sv1-settings
    Qt6::Core Qt6::Gui Qt6::Quick
    KF6::CoreAddons KF6::ConfigCore KF6::KCMUtils KF6::KCMUtilsQuick
)

add_subdirectory(keyboard)
add_subdirectory(audio)
add_subdirectory(face)
