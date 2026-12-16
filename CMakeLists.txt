cmake_minimum_required(VERSION 3.22)
project(PcrView VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Concurrent)
find_package(KF6CoreAddons 6.0 REQUIRED)
# Plasma 6.3 exports KF6::ConfigCore without resolving it in PlasmaConfig.cmake.
find_package(KF6Config 6.0 REQUIRED)
find_package(Plasma 6.0 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(TSS REQUIRED IMPORTED_TARGET tss2-esys tss2-tctildr)
# find_package(Plasma) already loads its helpers using their installed path.

kcoreaddons_add_plugin(org.kde.pcrview
    SOURCES src/pcrview.cpp
    INSTALL_NAMESPACE "plasma/applets"
)
target_link_libraries(org.kde.pcrview PRIVATE
    Qt6::Core Qt6::Concurrent KF6::CoreAddons Plasma::Plasma PkgConfig::TSS
)
plasma_install_package(package org.kde.pcrview)

option(BUILD_TESTING "Build the PcrView integration tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
