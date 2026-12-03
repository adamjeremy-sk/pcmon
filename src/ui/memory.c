// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Draws RAM and swap use and runs "Move swap to RAM" through the root helper.

#include "ui/memory.h"

#include "core/ram.h"
#include "ui/label.h"
#include "ui/section.h"

#define GIB (1024.0 * 1024.0 * 1024.0)

struct PcmonMemory {
    PcmonSection *section;
    const PcmonPrivileged *privileged;
    GCancellable *cancellable;
    GtkWidget *actions; // the button and the result line below it
    GtkWidget *button;
    GtkWidget *result;
    PcmonRam ram; // the newest reading
    gboolean running;
};

// "12.0 / 31.1 GiB  (39%)" and a bar.
static void usage_row(PcmonSection *section, const char *key, const char *name, double used,
                      double total) {
    double frac = used / total;
    char *text = g_strdup_printf("%.1f / %.1f GiB  (%.0f%%)", used / GIB, total / GIB, frac * 100);
    pcmon_row_update(pcmon_section_row(section, key, name), text, frac, PCMON_USAGE_WARN,
                     PCMON_USAGE_CRIT);
    g_free(text);
}

static gboolean has_swap(const PcmonRam *ram) {
    return ram->present && ram->swap_total.set && ram->swap_total.value > 0 &&
           pcmon_ram_swap_used(ram).set;
}

// Enables the button only when the move fits; otherwise its tooltip says why not.
static void refresh(PcmonMemory *m) {
    char text[160];
    const char *why = pcmon_privileged_unavailable(m->privileged);
    gboolean fits = FALSE;
    if (m->running) {
        why = "Moving…";
    } else if (why == NULL) {
        PcmonSwapPlan plan = pcmon_ram_swap_plan(&m->ram);
        pcmon_swap_plan_describe(&plan, text, sizeof text);
        why = text;
        fits = plan.verdict == PCMON_SWAP_FITS;
    }
    gtk_button_set_label(GTK_BUTTON(m->button), m->running ? "Moving…" : "Move swap to RAM");
    gtk_widget_set_sensitive(m->button, fits);
    gtk_widget_set_tooltip_text(m->button, why);
    // Kept while a move runs (swap is briefly 0 while an area is off) and while it has news.
    gtk_widget_set_visible(m->actions,
                           has_swap(&m->ram) || m->running || gtk_widget_get_visible(m->result));
}

static void on_moved(const char *error, gpointer data) {
    PcmonMemory *m = data;
    m->running = FALSE;
    gtk_label_set_text(GTK_LABEL(m->result), error != NULL ? error : "Moved to RAM");
    gtk_widget_set_visible(m->result, TRUE);
    refresh(m);
}

static void on_move_clicked(GtkButton *button, gpointer data) {
    (void)button;
    PcmonMemory *m = data;
    static const char *const kArgs[] = {"move-to-ram", NULL};
    m->running = TRUE;
    gtk_widget_set_visible(m->result, FALSE);
    refresh(m);
    pcmon_privileged_run(m->privileged, kArgs, m->cancellable, on_moved, m);
}

PcmonMemory *pcmon_memory_new(GtkBox *parent, const PcmonPrivileged *privileged,
                              GCancellable *cancellable) {
    PcmonMemory *m = g_new0(PcmonMemory, 1);
    m->privileged = privileged;
    m->cancellable = cancellable;
    m->section = pcmon_section_new(parent, "Memory", "Memory info unavailable");
    m->button = gtk_button_new_with_label("Move swap to RAM");
    gtk_widget_set_halign(m->button, GTK_ALIGN_START);
    m->result = pcmon_label_new("", "dim", TRUE, FALSE);
    gtk_widget_set_visible(m->result, FALSE);
    m->actions = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_box_append(GTK_BOX(m->actions), m->button);
    gtk_box_append(GTK_BOX(m->actions), m->result);
    gtk_box_append(GTK_BOX(m->section->container), m->actions); // below the rows
    g_signal_connect(m->button, "clicked", G_CALLBACK(on_move_clicked), m);
    refresh(m);
    return m;
}

void pcmon_memory_update(PcmonMemory *memory, const PcmonRam *ram) {
    memory->ram = *ram;
    pcmon_section_begin(memory->section);
    if (ram->present && ram->total > 0) {
        usage_row(memory->section, "ram", "RAM", ram->used, ram->total);
    }
    if (has_swap(ram)) {
        usage_row(memory->section, "swap", "Swap", pcmon_ram_swap_used(ram).value,
                  ram->swap_total.value);
    }
    pcmon_section_finish(memory->section);
    refresh(memory);
}

void pcmon_memory_free(PcmonMemory *memory) {
    if (memory == NULL) {
        return;
    }
    pcmon_section_free(memory->section);
    g_free(memory);
}
