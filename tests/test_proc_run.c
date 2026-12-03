// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for running a helper program with a time limit: output, failures and timeouts.

#include <glib.h>
#include <string.h>

#include "core/proc_run.h"

// Generous upper bound for a call whose limit is 500 ms, so a busy machine does not fail it.
#define QUICK_US (1500 * 1000)

// Runs `sh -c script` with the limit and returns its output; *elapsed_us gets how long it took.
static char *run_sh(const char *script, int timeout_ms, gint64 *elapsed_us) {
    char *argv[] = {"sh", "-c", (char *)script, NULL};
    gint64 start = g_get_monotonic_time();
    char *out = pcmon_run_capture(argv, timeout_ms);
    if (elapsed_us != NULL) {
        *elapsed_us = g_get_monotonic_time() - start;
    }
    return out;
}

static void test_success_returns_output(void) {
    char *out = run_sh("echo hello; echo world", 5000, NULL);
    g_assert_cmpstr(out, ==, "hello\nworld\n");
    g_free(out);
    out = run_sh(":", 5000, NULL); // no output is still success
    g_assert_cmpstr(out, ==, "");
    g_free(out);
}

// More than a pipe buffer holds: the output must be read while the program is still writing.
static void test_large_output(void) {
    char *out =
        run_sh("i=0; while [ $i -lt 20000 ]; do echo 0123456789; i=$((i+1)); done", 10000, NULL);
    g_assert_nonnull(out);
    g_assert_cmpuint(strlen(out), ==, 20000 * 11);
    g_free(out);
}

static void test_nonzero_exit_is_null(void) {
    g_assert_null(run_sh("echo partial; exit 3", 5000, NULL));
    g_assert_null(run_sh("exit 1", 5000, NULL));
}

static void test_killed_by_signal_is_null(void) {
    g_assert_null(run_sh("echo partial; kill -KILL $$", 5000, NULL));
    g_assert_null(run_sh("echo partial; kill -TERM $$", 5000, NULL));
}

static void test_slow_program_times_out(void) {
    gint64 elapsed = 0;
    g_assert_null(run_sh("echo early; exec sleep 5", 500, &elapsed));
    g_assert_cmpint(elapsed, >=, 500 * 1000);
    g_assert_cmpint(elapsed, <, QUICK_US);
}

// Output ends at once, but the program keeps running: waiting for its exit has the same limit.
static void test_closed_output_still_times_out(void) {
    gint64 elapsed = 0;
    g_assert_null(run_sh("echo early; exec 1>&-; exec sleep 5", 500, &elapsed));
    g_assert_cmpint(elapsed, >=, 500 * 1000);
    g_assert_cmpint(elapsed, <, QUICK_US);
}

static void test_missing_program_is_null(void) {
    char *argv[] = {"pcmon-test-no-such-program", NULL};
    g_assert_null(pcmon_run_capture(argv, 5000));
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/proc_run/success_returns_output", test_success_returns_output);
    g_test_add_func("/proc_run/large_output", test_large_output);
    g_test_add_func("/proc_run/nonzero_exit_is_null", test_nonzero_exit_is_null);
    g_test_add_func("/proc_run/killed_by_signal_is_null", test_killed_by_signal_is_null);
    g_test_add_func("/proc_run/slow_program_times_out", test_slow_program_times_out);
    g_test_add_func("/proc_run/closed_output_still_times_out", test_closed_output_still_times_out);
    g_test_add_func("/proc_run/missing_program_is_null", test_missing_program_is_null);
    return g_test_run();
}
