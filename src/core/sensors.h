// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads the whole machine into one PcmonSnapshot; the state needed between reads lives here.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

typedef struct PcmonSensors PcmonSensors;

// root is "/" for the real machine, or a fake tree holding sys/ and proc/ (for tests). Only the
// real machine runs lspci and nvidia-smi.
PcmonSensors *pcmon_sensors_new(const char *root);
void pcmon_sensors_free(PcmonSensors *sensors);

// One reading of CPU, GPUs, fans and RAM. CPU load is measured since the previous call; the
// very first call waits a quarter of a second to have something to compare with.
// Blocks, so call it from a worker thread. The caller frees the snapshot.
PcmonSnapshot *pcmon_sensors_collect(PcmonSensors *sensors);

G_END_DECLS
