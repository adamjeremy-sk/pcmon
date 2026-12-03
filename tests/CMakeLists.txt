# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Unit tests (GLib's test framework) and the repository checks run by ctest.
add_library(pcmon_test_support STATIC fixture.c)
target_include_directories(pcmon_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pcmon_test_support PUBLIC pcmon_core PRIVATE pcmon_warnings)
# Capture files of other machines (see src/core/capture.h), found from the build tree.
target_compile_definitions(pcmon_test_support
                           PUBLIC PCMON_TEST_MACHINES="${CMAKE_CURRENT_SOURCE_DIR}/machines")

foreach(name IN ITEMS test_fsread test_hwmon test_cpu test_ram test_gpu test_sensors
                      test_settings test_format test_proc_run test_capture test_machines)
    add_executable(${name} ${name}.c)
    target_link_libraries(${name} PRIVATE pcmon_test_support pcmon_warnings)
    add_test(NAME ${name} COMMAND ${name})
endforeach()

# The swap rules shared with the root helper.
add_executable(test_swap test_swap.c)
target_link_libraries(test_swap PRIVATE pcmon_test_support pcmon_warnings)
add_test(NAME test_swap COMMAND test_swap)

# The helper's argument checks (the helper is built only with the window).
if(TARGET pcmon-swap-helper)
    add_executable(test_helper test_helper.c)
    target_link_libraries(test_helper PRIVATE pcmon_test_support pcmon_warnings)
    target_compile_definitions(test_helper
                               PRIVATE PCMON_HELPER_PATH="$<TARGET_FILE:pcmon-swap-helper>")
    add_dependencies(test_helper pcmon-swap-helper)
    add_test(NAME test_helper COMMAND test_helper)
endif()

# The src/core headers compiled as C++17, as the host application includes them. Built only when
# a C++ compiler is found, so a machine without one still builds and tests everything else.
include(CheckLanguage)
check_language(CXX)
# check_language keeps a CMAKE_CXX_COMPILER given on the command line without trying it.
if(CMAKE_CXX_COMPILER)
    find_program(PCMON_CXX_FOUND NAMES "${CMAKE_CXX_COMPILER}" NO_CACHE)
endif()
if(PCMON_CXX_FOUND)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    add_executable(cxx_headers cxx_headers.cpp)
    # pcmon_warnings is not C-only: g++ and clang++ take the same options.
    target_link_libraries(cxx_headers PRIVATE pcmon_test_support pcmon_warnings)
    add_test(NAME cxx_headers COMMAND cxx_headers)
else()
    message(STATUS "No C++ compiler found: the C++ header test (cxx_headers) is not built")
endif()

# Writes the fake machine to a folder; handy for running pcmon-sensors against it by hand.
add_executable(make_fixture make_fixture.c)
target_link_libraries(make_fixture PRIVATE pcmon_test_support pcmon_warnings)

add_test(NAME SourceCheck.Repo COMMAND bash ${PROJECT_SOURCE_DIR}/tools/check_sources.sh)
add_test(NAME Format.Check COMMAND bash ${PROJECT_SOURCE_DIR}/tools/check_format.sh)
set_tests_properties(Format.Check PROPERTIES SKIP_RETURN_CODE 77)
