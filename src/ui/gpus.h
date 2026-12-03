// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One section per GPU, kept from one snapshot to the next, and the "No GPU found" line.

#pragma once

#include <gtk/gtk.h>

#include "core/settings.h"
#include "core/types.h"

typedef struct PcGpus PcGpus;

// Appends the GPU sections' box and the "No GPU found" line to parent. settings is read at
// every update (not owned).
PcGpus *pc_gpus_new(GtkBox *parent, const PcSettings *settings);

// Draws every GPU of gpus (PcGpu*) and hides the sections of GPUs that are gone.
void pc_gpus_update(PcGpus *gpus, const GPtrArray *list);

void pc_gpus_free(PcGpus *gpus);
