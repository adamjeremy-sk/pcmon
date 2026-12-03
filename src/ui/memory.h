// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Memory section: RAM and swap bars and the "Move swap to RAM" button.

#pragma once

#include <gtk/gtk.h>

#include "core/types.h"
#include "ui/privileged.h"

typedef struct PcmonMemory PcmonMemory;

// Appends the section to parent. The button runs the helper through privileged; cancellable
// is cancelled when the window goes away (neither is owned).
PcmonMemory *pcmon_memory_new(GtkBox *parent, const PcmonPrivileged *privileged,
                              GCancellable *cancellable);

// Draws a reading. The swap row and the button are hidden while the machine has no swap.
void pcmon_memory_update(PcmonMemory *memory, const PcmonRam *ram);

// Cancel the cancellable first if a move may still be running.
void pcmon_memory_free(PcmonMemory *memory);
