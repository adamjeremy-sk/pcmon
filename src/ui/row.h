// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One reading: a name on the left, a value on the right and an optional coloured bar below.

#pragma once

#include <gtk/gtk.h>

// Fractions at which a bar turns orange and then red.
#define PCMON_TEMP_WARN 0.75 // as a fraction of the sensor's critical temperature
#define PCMON_TEMP_CRIT 0.90
#define PCMON_USAGE_WARN 0.70 // as a fraction of capacity
#define PCMON_USAGE_CRIT 0.90

typedef struct {
    GtkWidget *box; // add this to a container
    GtkWidget *name;
    GtkWidget *value;
    GtkWidget *bar;
} PcmonRow;

PcmonRow *pcmon_row_new(const char *name);

// Shows text on the right. A frac of 0..1 shows the bar, coloured by the two thresholds;
// a negative frac hides it.
void pcmon_row_update(PcmonRow *row, const char *text, double frac, double warn, double crit);

// The widgets belong to their parent; this frees only the PcmonRow itself.
void pcmon_row_free(PcmonRow *row);
