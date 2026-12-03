// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Memory section: RAM and swap bars and the "Move swap to RAM" button.

#pragma once

#include <gtk/gtk.h>

#include "core/types.h"
#include "ui/privileged.h"

typedef struct PcMemory PcMemory;

// Appends the section to parent. The button runs the helper through privileged; cancellable
// is cancelled when the window goes away (neither is owned).
PcMemory *pc_memory_new(GtkBox *parent, const PcPrivileged *privileged, GCancellable *cancellable);

// Draws a reading. The swap row and the button are hidden while the machine has no swap.
void pc_memory_update(PcMemory *memory, const PcRam *ram);

// Cancel the cancellable first if a move may still be running.
void pc_memory_free(PcMemory *memory);
