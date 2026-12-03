// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The swappiness controls of the Options popover: value, Apply and "Keep after restart".

#pragma once

#include <gtk/gtk.h>

#include "core/types.h"
#include "ui/privileged.h"

typedef struct PcmonSwappiness PcmonSwappiness;

// Builds the controls. Apply runs the helper through privileged; cancellable is cancelled when
// the window goes away (neither is owned).
PcmonSwappiness *pcmon_swappiness_new(const PcmonPrivileged *privileged, GCancellable *cancellable);

// The controls, to place in the popover (owned by whatever it is added to).
GtkWidget *pcmon_swappiness_widget(const PcmonSwappiness *swappiness);

// Shows the system's current value (unless the user is editing it); unset values are skipped.
void pcmon_swappiness_update(PcmonSwappiness *swappiness, PcmonOpt current);

// Cancel the cancellable first if Apply may still be running.
void pcmon_swappiness_free(PcmonSwappiness *swappiness);
