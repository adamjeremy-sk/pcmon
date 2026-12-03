// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes a snapshot as JSON, for the pcmon-sensors tool and for checking against the Python.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

// Indented JSON (two spaces) with the same field names the Python version printed.
char *pcmon_snapshot_to_json(const PcmonSnapshot *snap);

G_END_DECLS
