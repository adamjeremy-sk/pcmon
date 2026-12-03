// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Every src/core header compiled as C++17, as the host application includes them, and linked.

#include <cstring>

// All of src/core: a header without its C++ guards fails to compile or link here. A new header in
// src/core belongs in this list.
#include "core/capture.h"
#include "core/capture_text.h"
#include "core/capture_tree.h"
#include "core/cpu.h"
#include "core/format.h"
#include "core/fsread.h"
#include "core/gpu.h"
#include "core/hwmon.h"
#include "core/json.h"
#include "core/nvidia.h"
#include "core/proc_run.h"
#include "core/ram.h"
#include "core/sensors.h"
#include "core/settings.h"
#include "core/swapplan.h"
#include "core/types.h"

#include "fixture.h"

// The fake machine read from C++; the calls link only when the headers declare them extern "C".
static void test_sensors_from_cxx() {
    char *root = pcmon_fixture_make();
    g_assert_nonnull(root);
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);
    g_assert_cmpuint(snap->gpus->len, ==, 2);
    char *json = pcmon_snapshot_to_json(snap);
    g_assert_nonnull(std::strstr(json, "\"name\": \"12th Gen Intel(R) Core(TM) i5-12600K\""));
    g_free(json);
    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

// swapplan.h has plain extern "C" guards (it is libc only); types.h has inline functions.
static void test_swap_plan_from_cxx() {
    PcmonMeminfo info = pcmon_meminfo_parse("MemTotal:  8388608 kB\nMemAvailable:  6291456 kB\n"
                                            "SwapTotal:  2097152 kB\nSwapFree:  1048576 kB\n"
                                            "SwapCached:  0 kB\n");
    PcmonSwapPlan plan = pcmon_swap_plan(&info);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_FITS);
    g_assert_cmpuint(plan.need, ==, 1024ULL * 1024 * 1024);
    char text[128];
    pcmon_swap_plan_describe(&plan, text, sizeof text);
    g_assert_cmpstr(text, ==, "Moves 1.0 GiB from swap into RAM");

    g_assert_true(pcmon_some(1.5).set);
    g_assert_false(pcmon_none().set);
    g_assert_cmpuint(PCMON_CAPTURE_ERROR, !=, 0);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, nullptr);
    g_test_add_func("/cxx/sensors", test_sensors_from_cxx);
    g_test_add_func("/cxx/swap_plan", test_swap_plan_from_cxx);
    return g_test_run();
}
