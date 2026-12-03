// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Options popover: always on top, opacity, the shared-memory line, swap controls, fan names.

#pragma once

#include <gtk/gtk.h>

#include "core/settings.h"

typedef struct PcmonOptions PcmonOptions;

// Called after any control changed; settings already hold the new values.
typedef void (*PcmonOptionsChanged)(gpointer user_data);

// Builds the controls from settings (which the options keep updating; not owned).
// swap_controls (may be NULL) is placed above the fan names; it works on its own and does not
// call changed.
PcmonOptions *pcmon_options_new(PcmonSettings *settings, GtkWidget *swap_controls,
                                PcmonOptionsChanged changed, gpointer user_data);
void pcmon_options_free(PcmonOptions *options);

// The "Options" button to place in the window.
GtkWidget *pcmon_options_button(const PcmonOptions *options);

// Adds a name box for this fan the first time it is seen, beside label (the sensor's own label,
// such as "nct6687 fan1"). The name is stored under fan_id (see pcmon_fan_id).
void pcmon_options_ensure_fan(PcmonOptions *options, const char *fan_id, const char *label);
