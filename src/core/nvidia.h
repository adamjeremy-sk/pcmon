// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// NVIDIA cards: the proprietary driver exposes nothing in sysfs, so nvidia-smi is asked.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

typedef struct {
    char *name;
    PcmonOpt temp;  // degrees C
    PcmonOpt used;  // VRAM bytes
    PcmonOpt total; // VRAM bytes
    PcmonOpt fan_pct;
    PcmonOpt load; // percent
} PcmonNvidiaGpu;

// The columns that pcmon_parse_nvidia_smi expects, in this order.
#define PCMON_SMI_QUERY                                                                            \
    "pci.bus_id,name,temperature.gpu,memory.used,memory.total,fan.speed,utilization.gpu"

// Parses `nvidia-smi --query-gpu=PCMON_SMI_QUERY --format=csv,noheader,nounits` output into a table
// keyed by PCI slot ("0000:01:00.0", lower case) holding PcmonNvidiaGpu*.
GHashTable *pcmon_parse_nvidia_smi(const char *text);

// Produces what `nvidia-smi --query-gpu=PCMON_SMI_QUERY --format=csv,noheader,nounits` prints
// (g_free'd by the caller), or NULL when there is no answer.
typedef char *(*PcmonSmiRun)(gpointer data);

// Asks nvidia-smi (at most once every two seconds); the table is owned by the cache and stays
// valid until the next call. Empty when nvidia-smi is not installed, or when the cache was made
// with enabled FALSE (tests run on a fake tree and must not ask the real machine).
typedef struct PcmonNvidiaCache PcmonNvidiaCache;
PcmonNvidiaCache *pcmon_nvidia_cache_new(gboolean enabled);
// The same, but run(data) stands in for nvidia-smi. For tests.
PcmonNvidiaCache *pcmon_nvidia_cache_new_with(PcmonSmiRun run, gpointer data);
const GHashTable *pcmon_nvidia_cache_get(PcmonNvidiaCache *cache);
void pcmon_nvidia_cache_free(PcmonNvidiaCache *cache);

G_END_DECLS
