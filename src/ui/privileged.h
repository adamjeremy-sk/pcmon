// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs pcmon-swap-helper as root through pkexec without blocking the window.

#pragma once

#include <gio/gio.h>

typedef struct PcmonPrivileged PcmonPrivileged;

// Looks for pkexec in PATH and for the helper: first at <folder of this program>/../libexec/
// pcmon/pcmon-swap-helper, then, only while pcmon runs from its build tree, in that tree.
PcmonPrivileged *pcmon_privileged_new(void);
void pcmon_privileged_free(PcmonPrivileged *privileged);

// Why the helper cannot be run (such as "pkexec is not installed"), or NULL when it can.
const char *pcmon_privileged_unavailable(const PcmonPrivileged *privileged);

// Called on the main thread when the helper has finished: error is NULL on success, otherwise
// a message for the user ("Cancelled", the helper's own error, ...).
typedef void (*PcmonPrivilegedDone)(const char *error, gpointer user_data);

// Runs "pkexec HELPER args..." (args is NULL-terminated), which shows the desktop's password
// dialog. done is called later, or at once if pkexec cannot be started. Once cancellable is
// cancelled, done is never called, so user_data may be freed; the helper itself is never
// stopped, so a swap area is never left half-moved.
void pcmon_privileged_run(const PcmonPrivileged *privileged, const char *const *args,
                          GCancellable *cancellable, PcmonPrivilegedDone done, gpointer user_data);
