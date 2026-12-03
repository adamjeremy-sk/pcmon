# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The GTK 4 program. Needs libgtk-4-dev; libx11-dev is optional (always-on-top on X11).
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4>=4.12) # gtk_css_provider_load_from_string
pkg_check_modules(X11 IMPORTED_TARGET x11)

add_executable(pcmon
    main.c window.c options.c poller.c section.c row.c label.c style.c keep_above.c gpus.c
    memory.c swappiness.c privileged.c)
target_include_directories(pcmon PRIVATE ${PROJECT_SOURCE_DIR}/src)
# Run from this build tree, pcmon uses the helper built next to it (see privileged.c).
target_compile_definitions(pcmon PRIVATE PCMON_BUILD_DIR="${PROJECT_BINARY_DIR}"
                                         PCMON_HELPER_BUILD_PATH="$<TARGET_FILE:pcmon-swap-helper>")
add_dependencies(pcmon pcmon-swap-helper)
target_link_libraries(pcmon PRIVATE pcmon_core PkgConfig::GTK4 pcmon_warnings)
if(X11_FOUND)
    target_compile_definitions(pcmon PRIVATE PCMON_HAVE_X11)
    target_link_libraries(pcmon PRIVATE PkgConfig::X11)
else()
    message(STATUS "libx11 not found: 'Always on top' will be disabled")
endif()
