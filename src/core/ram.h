// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// System memory and swap use from /proc/meminfo, and vm.swappiness.

#pragma once

#include "core/swapplan.h"
#include "core/types.h"

G_BEGIN_DECLS

// Parses /proc/meminfo text. used = MemTotal - MemAvailable (or MemFree when the kernel has
// no MemAvailable). present is FALSE when MemTotal is missing or 0, and then nothing else is
// set. The swap fields and available are set when their lines are there; swappiness never is.
PcmonRam pcmon_parse_meminfo(const char *text);

// Reads meminfo and sys/vm/swappiness under proc_root. swappiness stays unset when the file
// cannot be read or does not hold a number from 0 to 200.
PcmonRam pcmon_read_ram(const char *proc_root);

// Swap in use (SwapTotal - SwapFree, never below 0); unset when either is unknown.
PcmonOpt pcmon_ram_swap_used(const PcmonRam *ram);

// The "Move swap to RAM" rule (pcmon_swap_plan) applied to a reading.
PcmonSwapPlan pcmon_ram_swap_plan(const PcmonRam *ram);

G_END_DECLS
