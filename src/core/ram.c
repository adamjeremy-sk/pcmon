// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Turns /proc/meminfo (parsed in swapplan.c) into a PcmonRam and reads vm.swappiness.

#include "core/ram.h"

#include <string.h>

#include "core/fsread.h"

// A meminfo field as a PcmonOpt: set when the text had it.
static PcmonOpt field(const PcmonMeminfo *info, unsigned bit, uint64_t bytes) {
    return (info->have & bit) != 0 ? pcmon_some((double)bytes) : pcmon_none();
}

PcmonRam pcmon_parse_meminfo(const char *text) {
    PcmonRam ram = {0};
    PcmonMeminfo info = pcmon_meminfo_parse(text);
    if ((info.have & PCMON_MI_MEM_TOTAL) == 0 || info.mem_total == 0) {
        return ram;
    }
    double avail = 0.0;
    if (info.have & PCMON_MI_MEM_AVAILABLE) {
        avail = (double)info.mem_available;
    } else if (info.have & PCMON_MI_MEM_FREE) {
        avail = (double)info.mem_free;
    }
    ram.present = TRUE;
    ram.total = (double)info.mem_total;
    ram.used = ram.total - avail;
    ram.available = field(&info, PCMON_MI_MEM_AVAILABLE, info.mem_available);
    ram.swap_total = field(&info, PCMON_MI_SWAP_TOTAL, info.swap_total);
    ram.swap_free = field(&info, PCMON_MI_SWAP_FREE, info.swap_free);
    ram.swap_cached = field(&info, PCMON_MI_SWAP_CACHED, info.swap_cached);
    return ram;
}

PcmonRam pcmon_read_ram(const char *proc_root) {
    char *path = g_build_filename(proc_root, "meminfo", NULL);
    char *text = pcmon_read_text(path);
    g_free(path);
    PcmonRam ram = pcmon_parse_meminfo(text);
    g_free(text);

    path = g_build_filename(proc_root, "sys", "vm", "swappiness", NULL);
    text = pcmon_read_text(path);
    g_free(path);
    int swappiness;
    if (pcmon_swappiness_parse(text, &swappiness)) {
        ram.swappiness = pcmon_some(swappiness);
    }
    g_free(text);
    return ram;
}

PcmonOpt pcmon_ram_swap_used(const PcmonRam *ram) {
    if (!ram->swap_total.set || !ram->swap_free.set) {
        return pcmon_none();
    }
    return pcmon_some(MAX(ram->swap_total.value - ram->swap_free.value, 0.0));
}

// Copies a set, non-negative value into a meminfo field (NaN and huge values are left out).
static void take(PcmonMeminfo *info, unsigned bit, uint64_t *out, PcmonOpt value) {
    if (value.set && value.value >= 0.0 && value.value < (double)UINT64_MAX) {
        *out = (uint64_t)value.value;
        info->have |= bit;
    }
}

PcmonSwapPlan pcmon_ram_swap_plan(const PcmonRam *ram) {
    PcmonMeminfo info;
    memset(&info, 0, sizeof info);
    if (ram->present) {
        take(&info, PCMON_MI_MEM_TOTAL, &info.mem_total, pcmon_some(ram->total));
    }
    take(&info, PCMON_MI_MEM_AVAILABLE, &info.mem_available, ram->available);
    take(&info, PCMON_MI_SWAP_TOTAL, &info.swap_total, ram->swap_total);
    take(&info, PCMON_MI_SWAP_FREE, &info.swap_free, ram->swap_free);
    take(&info, PCMON_MI_SWAP_CACHED, &info.swap_cached, ram->swap_cached);
    return pcmon_swap_plan(&info);
}
