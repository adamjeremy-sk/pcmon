// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Temperatures and fans of one hwmon directory.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

// Every temp*_input of dir in degrees C, with its label and critical or maximum limit.
// Returns PcmonTemp* elements.
GPtrArray *pcmon_hwmon_temps(const char *dir);

// Every fanN_input of dir in RPM. prefix (may be "" or NULL) is put before each label. Each fan's
// id is "<prefix>/fanN", or "fanN" without a prefix; N comes from the file name, never the label.
// Returns PcmonFan* elements.
GPtrArray *pcmon_hwmon_fans(const char *dir, const char *prefix);

G_END_DECLS
