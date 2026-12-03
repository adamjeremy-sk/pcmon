// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs pcmon-swap-helper with wrong argument lists: each must end with status 2, doing nothing.

#include <grp.h>
#include <sys/wait.h>
#include <unistd.h>

#include <glib.h>

#include "core/swapplan.h"

#ifndef PCMON_HELPER_PATH
#error "PCMON_HELPER_PATH must name the built pcmon-swap-helper"
#endif

#define USAGE "usage: pcmon-swap-helper move-to-ram | swappiness N [--persist|--no-persist]\n"

// When the tests run as root, the helper runs as nobody (65534): an argument list it accepted by
// mistake then stops at the root check instead of changing this machine, and the test fails.
// This test never runs a valid command.
static void drop_root(gpointer data) {
    (void)data;
    if (geteuid() == 0 && (setgroups(0, NULL) != 0 || setgid(65534) != 0 || setuid(65534) != 0)) {
        _exit(99);
    }
}

// What the helper could change: the swappiness, the swap areas and the persist file.
static char *machine_state(void) {
    char *swappiness = NULL;
    char *swaps = NULL;
    g_file_get_contents("/proc/sys/vm/swappiness", &swappiness, NULL, NULL);
    g_file_get_contents("/proc/swaps", &swaps, NULL, NULL);
    char *state = g_strdup_printf("%s|%s|%d", swappiness != NULL ? swappiness : "?",
                                  swaps != NULL ? swaps : "?",
                                  g_file_test(PCMON_SWAPPINESS_CONF, G_FILE_TEST_EXISTS));
    g_free(swappiness);
    g_free(swaps);
    return state;
}

// Runs the helper with args (NULL-terminated) and checks that it refused them. With argc_zero,
// it runs with an empty argument vector, not even argv[0].
static void expect_usage(const char *const *args, gboolean argc_zero) {
    GPtrArray *argv = g_ptr_array_new();
    g_ptr_array_add(argv, PCMON_HELPER_PATH);
    if (!argc_zero) {
        g_ptr_array_add(argv, PCMON_HELPER_PATH);
        for (gsize i = 0; args[i] != NULL; i++) {
            g_ptr_array_add(argv, (gpointer)args[i]);
        }
    }
    g_ptr_array_add(argv, NULL);
    char *out = NULL;
    char *err = NULL;
    int status = -1;
    GError *error = NULL;
    gboolean ran = g_spawn_sync(NULL, (char **)argv->pdata, NULL, G_SPAWN_FILE_AND_ARGV_ZERO,
                                drop_root, NULL, &out, &err, &status, &error);
    g_assert_no_error(error);
    g_assert_true(ran);
    g_assert_true(WIFEXITED(status));
    g_assert_cmpint(WEXITSTATUS(status), ==, 2);
    g_assert_cmpstr(out, ==, "");
    g_assert_cmpstr(err, ==, USAGE);
    g_free(out);
    g_free(err);
    g_ptr_array_unref(argv);
}

static void test_bad_arguments_are_refused(void) {
    g_assert_true(g_file_test(PCMON_HELPER_PATH, G_FILE_TEST_IS_EXECUTABLE));
    static const char *const kCases[][6] = {
        {NULL},
        {"", NULL},
        {"move-to-ram", "now", NULL},
        {"move-to-ram", "", NULL},
        {"Move-To-Ram", NULL},
        {"move-to-ram ", NULL},
        {"--move-to-ram", NULL},
        {"--help", NULL},
        {"move-to-ram", "swappiness", "60", NULL},
        {"swappiness", NULL},
        {"swappiness", "-1", NULL},
        {"swappiness", "201", NULL},
        {"swappiness", "6 0", NULL},
        {"swappiness", "+5", NULL},
        {"swappiness", "", NULL},
        {"swappiness", "0x10", NULL},
        {"swappiness", "1000", NULL},
        {"swappiness", "60 --persist", NULL},
        {"swappiness", "--persist", "60", NULL},
        {"swappiness", "60", "--keep", NULL},
        {"swappiness", "60", "--persist=yes", NULL},
        {"swappiness", "60", "", NULL},
        {"swappiness", "60", "--persist", "extra", NULL},
        {"swappiness", "60", "--no-persist", "--persist", NULL},
    };
    char *before = machine_state();
    for (gsize i = 0; i < G_N_ELEMENTS(kCases); i++) {
        expect_usage(kCases[i], FALSE);
    }
    expect_usage(NULL, TRUE); // argc == 0
    char *after = machine_state();
    g_assert_cmpstr(after, ==, before);
    g_free(before);
    g_free(after);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/helper/bad_arguments_are_refused", test_bad_arguments_are_refused);
    return g_test_run();
}
