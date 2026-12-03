// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// CPU readings: busy time from /proc/stat, model name, and the package temperature.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

// Jiffy counters from the first line of /proc/stat.
typedef struct {
    gint64 total;
    gint64 idle; // idle plus iowait
} PcmonCpuTimes;

// Parses the "cpu " line of /proc/stat text. FALSE when it is missing or malformed.
gboolean pcmon_parse_cpu_times(const char *text, PcmonCpuTimes *out);

// Percent of time the CPU was busy between two samples, clamped to 0..100.
// FALSE when no time passed between them.
gboolean pcmon_cpu_load(const PcmonCpuTimes *prev, const PcmonCpuTimes *cur, double *out);

// The "model name" of /proc/cpuinfo under proc_root with white space collapsed ("" if absent).
char *pcmon_cpu_name(const char *proc_root);

// The whole-CPU temperature: a coretemp, k10temp, zenpower or cpu_thermal hwmon chip first
// (preferring its package / Tctl / Tdie reading), then a CPU thermal zone. NULL when none.
PcmonTemp *pcmon_cpu_temp(const char *sys_root);

G_END_DECLS
