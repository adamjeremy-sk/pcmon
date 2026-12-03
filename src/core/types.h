// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The plain data types of one sensor snapshot, and how to free them.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

// A number that may be missing (the Python original used None).
typedef struct {
    gboolean set;
    double value;
} PcmonOpt;

static inline PcmonOpt pcmon_some(double value) {
    PcmonOpt o = {TRUE, value};
    return o;
}

static inline PcmonOpt pcmon_none(void) {
    PcmonOpt o = {FALSE, 0.0};
    return o;
}

// One temperature in degrees C; crit is the sensor's own critical or maximum limit.
typedef struct {
    char *label;
    double value;
    PcmonOpt crit;
} PcmonTemp;

// One fan: RPM, or a percentage when percent is set (NVIDIA reports a percentage).
typedef struct {
    char *label;
    double value;
    gboolean percent;
    char *id; // stable key for settings.ini ("nct6687/fan1"), or NULL; see pcmon_hwmon_fans
} PcmonFan;

typedef struct {
    char *name;
    char *vendor;
    char *slot;             // PCI slot such as "0000:03:00.0", or NULL
    GPtrArray *temps;       // PcmonTemp*
    GPtrArray *fans;        // PcmonFan*
    PcmonOpt vram_used;     // bytes
    PcmonOpt vram_total;    // bytes
    PcmonOpt load;          // percent
    gboolean shared_memory; // integrated graphics that use system RAM
} PcmonGpu;

typedef struct {
    char *name;
    gboolean has_temp;
    PcmonTemp temp; // label owned by the snapshot when has_temp is set
    PcmonOpt load;  // percent
} PcmonCpu;

// Memory and swap from /proc/meminfo, in bytes, and vm.swappiness. Unset fields were not found.
typedef struct {
    gboolean present;
    double used;          // bytes
    double total;         // bytes
    PcmonOpt available;   // MemAvailable
    PcmonOpt swap_total;  // 0 when the machine has no swap
    PcmonOpt swap_free;   // unused swap
    PcmonOpt swap_cached; // swapped-out pages that RAM also still holds
    PcmonOpt swappiness;  // /proc/sys/vm/swappiness, 0..200
} PcmonRam;

typedef struct {
    PcmonCpu cpu;
    GPtrArray *gpus; // PcmonGpu*
    GPtrArray *fans; // PcmonFan*, every fan that does not belong to a GPU
    PcmonRam ram;
} PcmonSnapshot;

PcmonTemp *pcmon_temp_new(const char *label, double value, PcmonOpt crit);
PcmonFan *pcmon_fan_new(const char *label, double value, gboolean percent);
GPtrArray *pcmon_temp_array_new(void);
GPtrArray *pcmon_fan_array_new(void);
void pcmon_temp_free(PcmonTemp *temp);
void pcmon_fan_free(PcmonFan *fan);
void pcmon_gpu_free(PcmonGpu *gpu);
PcmonSnapshot *pcmon_snapshot_new(void);
void pcmon_snapshot_free(PcmonSnapshot *snap);

G_END_DECLS
