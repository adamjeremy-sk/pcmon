// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Text and ratios the window shows: temperature names, fan names, fan speeds, bar fractions.

#pragma once

#include "core/types.h"

G_BEGIN_DECLS

// "edge" -> "Edge temp", "junction" -> "Junction temp", "mem" -> "Memory temp",
// "temp3" -> "Temperature", anything else unchanged. Caller frees.
char *pcmon_temp_name(const char *label);

// How close a temperature is to its critical limit, 0..1 (100 C when the sensor has none).
double pcmon_temp_frac(const PcmonTemp *temp);

// "1,234 RPM" or "45%". Caller frees.
char *pcmon_format_fan(const PcmonFan *fan);

// "Fan" for a lone fan, "fan3" -> "Fan 3" (any case), otherwise the label itself. Caller frees.
char *pcmon_fan_name(const PcmonFan *fan, guint fan_count);

// The key a fan's name is stored under in settings.ini: the fan's id ("nct6687/fan1", set by
// pcmon_hwmon_fans), or its whole label when it has no id. Caller frees.
char *pcmon_fan_id(const PcmonFan *fan);

G_END_DECLS
