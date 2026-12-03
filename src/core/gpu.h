// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Finds every GPU under /sys/class/drm and reads its load, temperatures, VRAM and fans.

#pragma once

#include "core/nvidia.h"
#include "core/types.h"

G_BEGIN_DECLS

// Turns one `lspci -mm` line into a short GPU name, for example
// "Radeon RX 7900 XTX" (prefixed with the vendor when the name does not contain it).
// NULL when the line cannot be understood.
char *pcmon_pretty_gpu_name(const char *lspci_line, const char *vendor_name);

typedef struct PcmonGpuReader PcmonGpuReader;

// sys_root is "/sys" or a fake tree for tests. run_helpers lets the reader start lspci and
// nvidia-smi (only while an NVIDIA card is present); it is FALSE for a fake tree, because those
// programs describe the real machine.
PcmonGpuReader *pcmon_gpu_reader_new(const char *sys_root, gboolean run_helpers);
// For tests: like run_helpers FALSE, but NVIDIA readings come from run(data) instead of
// nvidia-smi, so a test can see whether and how often the reader asks for them.
PcmonGpuReader *pcmon_gpu_reader_new_with_smi(const char *sys_root, PcmonSmiRun run, gpointer data);
void pcmon_gpu_reader_free(PcmonGpuReader *reader);

// Returns PcmonGpu* elements. When devs is not NULL it receives (as g_free'd strings in a set)
// the resolved device paths of the GPUs, so their hwmon fans can be left out of the system fans.
GPtrArray *pcmon_gpu_reader_read(PcmonGpuReader *reader, GHashTable *devs);

G_END_DECLS
