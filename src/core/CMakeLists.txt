# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The sensor library (GLib only, no GTK) and the pcmon-sensors command line tool.
add_library(pcmon_core STATIC
    types.c fsread.c hwmon.c cpu.c ram.c proc_run.c nvidia.c gpu.c sensors.c json.c
    settings.c format.c capture.c capture_tree.c capture_text.c capture_load.c)
target_include_directories(pcmon_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(pcmon_core PUBLIC PkgConfig::GLIB2 PRIVATE pcmon_warnings)
# A capture names the pcmon version that made it.
target_compile_definitions(pcmon_core PRIVATE PCMON_VERSION="${PROJECT_VERSION}")

add_executable(pcmon-sensors sensors_dump.c)
target_link_libraries(pcmon-sensors PRIVATE pcmon_core pcmon_warnings)
# Plain C, no GLib: also compiled into pcmon-swap-helper (src/helper).
target_sources(pcmon_core PRIVATE swapplan.c)
