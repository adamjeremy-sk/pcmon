# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Top-level build: C11, GLib and GTK 4; also usable from a host project with add_subdirectory().
cmake_minimum_required(VERSION 3.28)
project(pcmon VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON) # gnu11: the POSIX calls (realpath, poll, kill) need it
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PCMON_BUILD_UI "Build the GTK 4 window (turn off to build only the sensor code and tests)" ON)
option(PCMON_WERROR "Treat compiler warnings as errors (for development and CI)" OFF)
# A host project that pulls pcmon in with add_subdirectory() gets neither by default.
option(PCMON_BUILD_TESTS "Build the unit tests and add them to ctest" ${PROJECT_IS_TOP_LEVEL})
option(PCMON_INSTALL "Add the install rules for the programs, icon and menu entry"
       ${PROJECT_IS_TOP_LEVEL})

add_library(pcmon_warnings INTERFACE)
target_compile_options(pcmon_warnings INTERFACE -Wall -Wextra -Wno-cast-function-type)
if(PCMON_WERROR)
    target_compile_options(pcmon_warnings INTERFACE -Werror)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GLIB2 REQUIRED IMPORTED_TARGET glib-2.0)

add_subdirectory(src/core)
if(PCMON_BUILD_UI)
    add_subdirectory(src/helper) # only the window uses it
    add_subdirectory(src/ui)
endif()
if(PCMON_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(PCMON_INSTALL)
    include(GNUInstallDirs)
    install(TARGETS pcmon-sensors RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(PCMON_BUILD_UI)
        install(TARGETS pcmon RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
        install(FILES data/io.github.adamjeremy_sk.Pcmon.desktop
                DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES data/pcmon.svg
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
        install(FILES data/pcmon.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
    endif()
endif()
