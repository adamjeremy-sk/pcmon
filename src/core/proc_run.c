// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Starts a child process, collects its output without blocking forever, and reaps it.

#include "core/proc_run.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#define WAIT_SLICE_US 2000 // how often to look whether the child has exited

// Reads fd into output until end of file. FALSE when the deadline passes first or reading fails.
static gboolean read_all(int fd, GString *output, gint64 deadline) {
    for (;;) {
        gint64 left_us = deadline - g_get_monotonic_time();
        if (left_us <= 0) {
            return FALSE;
        }
        struct pollfd pfd = {fd, POLLIN, 0};
        int ready = poll(&pfd, 1, (int)MIN(left_us / 1000 + 1, G_MAXINT));
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready < 0) {
            return FALSE;
        }
        if (ready == 0) {
            continue; // timed out: the deadline check above ends the loop
        }
        char buffer[4096];
        ssize_t n = read(fd, buffer, sizeof buffer);
        if (n > 0) {
            g_string_append_len(output, buffer, n);
        } else if (n == 0) {
            return TRUE; // end of output
        } else if (errno != EINTR && errno != EAGAIN) {
            return FALSE;
        }
    }
}

typedef enum { CHILD_EXITED, CHILD_RUNNING, CHILD_GONE } ChildState;

// Waits for the child to end, at most until the deadline. CHILD_GONE when it cannot be waited
// for (somebody else reaped it), so its pid must not be signalled any more.
static ChildState wait_until(GPid pid, int *status, gint64 deadline) {
    for (;;) {
        pid_t done = waitpid(pid, status, WNOHANG);
        if (done == pid) {
            return CHILD_EXITED;
        }
        if (done < 0) {
            if (errno == EINTR) {
                continue;
            }
            return CHILD_GONE;
        }
        gint64 left_us = deadline - g_get_monotonic_time();
        if (left_us <= 0) {
            return CHILD_RUNNING;
        }
        g_usleep(MIN(left_us, WAIT_SLICE_US));
    }
}

char *pcmon_run_capture(char *const *argv, int timeout_ms) {
    GPid pid = 0;
    int out_fd = -1;
    if (!g_spawn_async_with_pipes(NULL, (char **)argv, NULL,
                                  G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD |
                                      G_SPAWN_STDERR_TO_DEV_NULL,
                                  NULL, NULL, &pid, NULL, &out_fd, NULL, NULL)) {
        return NULL;
    }
    GString *output = g_string_new(NULL);
    // One deadline for the whole run: reading the output and waiting for the exit.
    gint64 deadline = g_get_monotonic_time() + (gint64)timeout_ms * 1000;
    gboolean complete = read_all(out_fd, output, deadline);
    close(out_fd);
    int status = 0;
    ChildState state = complete ? wait_until(pid, &status, deadline) : CHILD_RUNNING;
    if (state == CHILD_RUNNING) {
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    g_spawn_close_pid(pid);
    if (state != CHILD_EXITED || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        g_string_free(output, TRUE);
        return NULL;
    }
    return g_string_free(output, FALSE);
}
