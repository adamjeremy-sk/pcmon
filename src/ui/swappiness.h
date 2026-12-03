// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The swappiness controls of the Options popover: value, Apply and "Keep after restart".

#pragma once

#include <gtk/gtk.h>

#include "core/types.h"
#include "ui/privileged.h"

typedef struct PcSwappiness PcSwappiness;

// Builds the controls. Apply runs the helper through privileged; cancellable is cancelled when
// the window goes away (neither is owned).
PcSwappiness *pc_swappiness_new(const PcPrivileged *privileged, GCancellable *cancellable);

// The controls, to place in the popover (owned by whatever it is added to).
GtkWidget *pc_swappiness_widget(const PcSwappiness *swappiness);

// Shows the system's current value (unless the user is editing it); unset values are skipped.
void pc_swappiness_update(PcSwappiness *swappiness, PcOpt current);

// Cancel the cancellable first if Apply may still be running.
void pc_swappiness_free(PcSwappiness *swappiness);
