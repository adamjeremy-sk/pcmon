// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the two files of pcmon-swap-helper share: exit statuses, messages, the swappiness command.

#pragma once

// The exit statuses, described at the top of pcmon-swap-helper.c.
enum { EXIT_OK = 0, EXIT_USAGE = 2, EXIT_NOT_ROOT = 3, EXIT_NO_FIT = 4, EXIT_FAILED = 5 };

// Prints "pcmon-swap-helper: " and the message as one line on stderr.
void say(const char *format, ...) __attribute__((format(printf, 1, 2)));

// What "swappiness N" does with PCMON_SWAPPINESS_CONF besides setting the value.
typedef enum {
    PERSIST_LEAVE,  // no option: leave the file as it is
    PERSIST_WRITE,  // --persist: write N into it
    PERSIST_REMOVE, // --no-persist: delete it if it exists
} Persist;

// Writes value (already checked: 0..PCMON_SWAPPINESS_MAX) to /proc/sys/vm/swappiness, then, only
// if the kernel took it, handles the file as persist says. Returns the exit status.
int set_swappiness(int value, Persist persist);
