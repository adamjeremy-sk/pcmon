// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs a helper program (lspci, nvidia-smi) and returns what it printed, with a time limit.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

// Runs argv (argv[0] is looked up in PATH) and returns its standard output. timeout_ms limits
// the whole call, reading and waiting for the exit alike; a program still running then is killed.
// NULL unless the program ran and exited normally with status 0 in time.
char *pcmon_run_capture(char *const *argv, int timeout_ms);

G_END_DECLS
