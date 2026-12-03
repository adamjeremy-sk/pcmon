// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A titled group of rows that are created on first use and hidden when a sensor goes away.

#pragma once

#include <gtk/gtk.h>

#include "ui/row.h"

typedef struct {
    GtkWidget *container; // the whole section; show or hide it as one
    GtkWidget *title;
    GtkWidget *box;   // holds the rows
    GtkWidget *empty; // shown when no row was reported
    GHashTable *rows; // key -> PcmonRow*
    GHashTable *seen; // keys reported since pcmon_section_begin
} PcmonSection;

// Appends the section to parent. empty_text is what to show when there are no rows.
PcmonSection *pcmon_section_new(GtkBox *parent, const char *title, const char *empty_text);

// One update round: begin, then pcmon_section_row for each reading, then finish.
void pcmon_section_begin(PcmonSection *section);

// The row for key (created on first use), with its name set. Marks it as seen.
PcmonRow *pcmon_section_row(PcmonSection *section, const char *key, const char *name);

// Hides the rows that were not reported and shows the empty text if none were.
void pcmon_section_finish(PcmonSection *section);

// FALSE when nothing was reported in the last round.
gboolean pcmon_section_has_rows(const PcmonSection *section);

void pcmon_section_free(PcmonSection *section);
