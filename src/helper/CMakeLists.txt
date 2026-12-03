# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# pcmon-swap-helper, run as root through pkexec. libc only: it links neither GLib nor pcmon_core.
add_executable(pcmon-swap-helper pcmon-swap-helper.c set_swappiness.c
                                 ${PROJECT_SOURCE_DIR}/src/core/swapplan.c)
target_include_directories(pcmon-swap-helper PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(pcmon-swap-helper PRIVATE pcmon_warnings)
