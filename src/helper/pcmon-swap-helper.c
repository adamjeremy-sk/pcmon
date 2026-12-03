// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Root helper that pcmon runs through pkexec: checks its arguments, then moves swap into RAM.

// Usage:
//   pcmon-swap-helper move-to-ram
//   pcmon-swap-helper swappiness N [--persist|--no-persist]
//
// move-to-ram re-reads /proc/meminfo and refuses unless the swapped-out data still fits in RAM
// (pcmon_swap_plan). Then, one area of /proc/swaps at a time, highest priority first, it calls
// swapoff(2), which pulls the area's pages into RAM, and swapon(2) with the area's priority.
// It checks the rule again before each further area and stops if memory has filled up. It never
// uses swapoff -a / swapon -a: zram and other areas outside fstab would not come back.
//
// swappiness (set_swappiness.c) writes N (0-200, decimal, at most 3 digits) to
// /proc/sys/vm/swappiness. Then --persist writes PCMON_SWAPPINESS_CONF (temporary file, fsync,
// rename) and --no-persist removes it; with neither, the file is left alone.
//
// Exit status:
//   0  done
//   2  wrong arguments (one usage line on stderr); nothing was done
//   3  not running as root; nothing was done
//   4  does not fit, or nothing to move; nothing was done, or move-to-ram stopped between two
//      areas, all of which are on
//   5  an operation failed; stderr says which. A swap area that could not be turned back on is
//      reported on a line starting with "WARNING".
//
// Every message is one line on stderr starting with "pcmon-swap-helper: ". Nothing comes from
// the environment: the paths are fixed and only libc is used (no GLib), so the code running as
// root stays small. The exit statuses are in helper.h.

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/swap.h>
#include <unistd.h>

#include "core/swapplan.h"
#include "helper/helper.h"

#define MEMINFO_PATH "/proc/meminfo"
#define SWAPS_PATH "/proc/swaps"
#define READ_MAX (512 * 1024) // far more than /proc/meminfo or /proc/swaps ever holds

void say(const char *format, ...) {
    va_list args;
    va_start(args, format);
    fputs("pcmon-swap-helper: ", stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

static void usage(void) {
    fputs("usage: pcmon-swap-helper move-to-ram | swappiness N [--persist|--no-persist]\n", stderr);
}

// Opens /dev/null on any of fds 0-2 that is closed, so a file opened later cannot become stderr.
static bool standard_fds_open(void) {
    for (int fd = 0; fd <= 2; fd++) {
        if (fcntl(fd, F_GETFD) == -1 && errno == EBADF) {
            int null = open("/dev/null", O_RDWR);
            if (null != fd) {
                return false;
            }
        }
    }
    return true;
}

// From here on, neither a closed terminal, Ctrl+C, nor pcmon closing the pipe (SIGPIPE) can stop
// the helper between turning an area off and on again. Only SIGKILL can.
static void ignore_signals(void) {
    static const int kSignals[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGPIPE};
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    for (size_t i = 0; i < sizeof kSignals / sizeof kSignals[0]; i++) {
        sigaction(kSignals[i], &action, NULL);
    }
}

// The whole of a /proc file as a new string, or NULL with errno set.
static char *read_proc(const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return NULL;
    }
    char *buf = malloc(READ_MAX);
    size_t len = 0;
    int err = 0;
    while (buf != NULL) {
        if (len == READ_MAX - 1) {
            err = EFBIG;
            break;
        }
        ssize_t n = read(fd, buf + len, READ_MAX - 1 - len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            err = n < 0 ? errno : 0;
            break;
        }
        len += (size_t)n;
    }
    if (buf == NULL) {
        err = ENOMEM;
    }
    close(fd);
    if (err != 0) {
        free(buf);
        errno = err;
        return NULL;
    }
    buf[len] = '\0';
    return buf;
}

// Reads /proc/meminfo and applies the rule. FALSE (after a message) when it cannot be read.
static bool read_plan(PcmonSwapPlan *plan) {
    char *text = read_proc(MEMINFO_PATH);
    if (text == NULL) {
        say("cannot read %s: %s", MEMINFO_PATH, strerror(errno));
        return false;
    }
    PcmonMeminfo info = pcmon_meminfo_parse(text);
    free(text);
    *plan = pcmon_swap_plan(&info);
    return true;
}

static int plan_status(const PcmonSwapPlan *plan) {
    return plan->verdict == PCMON_SWAP_UNKNOWN ? EXIT_FAILED : EXIT_NO_FIT;
}

// The active areas, or -1 after a message.
static int read_areas(PcmonSwapArea *areas) {
    char *text = read_proc(SWAPS_PATH);
    if (text == NULL) {
        say("cannot read %s: %s", SWAPS_PATH, strerror(errno));
        return -1;
    }
    int count = pcmon_swaps_parse(text, areas, PCMON_SWAP_AREAS_MAX);
    free(text);
    if (count < 0) {
        say("cannot understand %s", SWAPS_PATH);
    }
    return count;
}

// 1 when path is listed in /proc/swaps, 0 when not, -1 when that cannot be told.
static int is_active(const char *path) {
    static PcmonSwapArea areas[PCMON_SWAP_AREAS_MAX];
    int count = read_areas(areas);
    for (int i = 0; i < count; i++) {
        if (strcmp(areas[i].path, path) == 0) {
            return 1;
        }
    }
    return count < 0 ? -1 : 0;
}

// Turns one area off, which moves its pages into RAM, and on again with its old priority.
static int cycle(const PcmonSwapArea *area) {
    int flags = pcmon_swap_area_flags(area);
    if (swapoff(area->path) != 0) {
        say("could not empty %s: %s", area->path, strerror(errno));
        // A failed swapoff leaves the area on; make sure of that.
        int active = is_active(area->path);
        if (active == 0 && swapon(area->path, flags) != 0) {
            say("WARNING: swap area %s is OFF and could not be turned back on: %s. Turn it on "
                "with swapon.",
                area->path, strerror(errno));
        } else if (active < 0) {
            say("WARNING: could not check that swap area %s is still on; see %s", area->path,
                SWAPS_PATH);
        }
        return EXIT_FAILED;
    }
    if (swapon(area->path, flags) != 0) {
        say("WARNING: swap area %s is OFF: its data is in RAM, but it could not be turned back "
            "on: %s. Turn it on with swapon.",
            area->path, strerror(errno));
        return EXIT_FAILED;
    }
    return EXIT_OK;
}

static int move_to_ram(void) {
    char why[160];
    PcmonSwapPlan plan;
    if (!read_plan(&plan)) {
        return EXIT_FAILED;
    }
    if (plan.verdict != PCMON_SWAP_FITS) {
        pcmon_swap_plan_describe(&plan, why, sizeof why);
        say("%s", why);
        return plan_status(&plan);
    }
    static PcmonSwapArea areas[PCMON_SWAP_AREAS_MAX];
    int count = read_areas(areas);
    if (count < 0) {
        return EXIT_FAILED;
    }
    if (count == 0) {
        say("no swap area is active");
        return EXIT_NO_FIT;
    }
    int order[PCMON_SWAP_AREAS_MAX];
    pcmon_swaps_order(areas, count, order);
    for (int k = 0; k < count; k++) {
        const PcmonSwapArea *area = &areas[order[k]];
        if (k > 0) { // memory may have filled up while the last area was emptied
            if (!read_plan(&plan)) {
                return EXIT_FAILED;
            }
            if (plan.verdict == PCMON_SWAP_NOTHING) {
                return EXIT_OK; // the areas left hold nothing that RAM does not
            }
            if (plan.verdict != PCMON_SWAP_FITS) {
                pcmon_swap_plan_describe(&plan, why, sizeof why);
                say("stopped after %d of %d swap areas: %s", k, count, why);
                return plan_status(&plan);
            }
        }
        int status = cycle(area);
        if (status != EXIT_OK) {
            return status;
        }
    }
    return EXIT_OK;
}

int main(int argc, char **argv) {
    // Every argument is checked before anything is done.
    enum { NONE, MOVE, SWAPPINESS } command = NONE;
    int value = 0;
    Persist persist = PERSIST_LEAVE;
    if (argc == 2 && strcmp(argv[1], "move-to-ram") == 0) {
        command = MOVE;
    } else if ((argc == 3 || argc == 4) && strcmp(argv[1], "swappiness") == 0 &&
               pcmon_swappiness_parse(argv[2], &value)) {
        if (argc == 3) {
            command = SWAPPINESS;
        } else if (strcmp(argv[3], "--persist") == 0) {
            command = SWAPPINESS;
            persist = PERSIST_WRITE;
        } else if (strcmp(argv[3], "--no-persist") == 0) {
            command = SWAPPINESS;
            persist = PERSIST_REMOVE;
        }
    }
    if (command == NONE) {
        usage();
        return EXIT_USAGE;
    }
    if (geteuid() != 0) {
        say("must run as root; pcmon starts it through pkexec");
        return EXIT_NOT_ROOT;
    }
    if (!standard_fds_open()) {
        return EXIT_FAILED;
    }
    ignore_signals();
    return command == MOVE ? move_to_ram() : set_swappiness(value, persist);
}
