// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Draws each snapshot into the sections and keeps the settings file up to date.

#include "ui/window.h"

#include <stdio.h>
#include <time.h>

#include "core/format.h"
#include "core/settings.h"
#include "ui/gpus.h"
#include "ui/keep_above.h"
#include "ui/label.h"
#include "ui/memory.h"
#include "ui/options.h"
#include "ui/poller.h"
#include "ui/privileged.h"
#include "ui/section.h"
#include "ui/swappiness.h"

typedef struct {
    GtkWidget *window;
    PcSettings *settings;
    char *settings_path;
    PcOptions *options;
    PcPoller *poller;
    PcSnapshot *last; // newest snapshot, kept so a changed option can redraw at once
    PcSection *cpu;
    PcGpus *gpus;
    PcSection *fans;
    PcMemory *mem;
    PcSwappiness *swappiness;  // in the options popover
    PcPrivileged *privileged;  // runs the swap helper for mem and swappiness
    GCancellable *cancellable; // cancelled on destroy, so no helper result reaches freed memory
    GtkWidget *status;
    gboolean system_dark;  // the desktop's own choice, restored when the theme is "System"
    gboolean applied_dark; // what GtkSettings holds now
    guint theme_source;    // pending idle call that applies the theme, or 0
    guint save_source;     // pending timeout that writes settings.ini, or 0
} PcWindow;

static void render_cpu(PcWindow *w, const PcCpu *cpu) {
    char *title = cpu->name != NULL && cpu->name[0] != '\0'
                      ? g_strdup_printf("CPU  ·  %s", cpu->name)
                      : g_strdup("CPU");
    gtk_label_set_text(GTK_LABEL(w->cpu->title), title);
    g_free(title);
    pc_section_begin(w->cpu);
    if (cpu->load.set) {
        char *text = g_strdup_printf("%.0f%%", cpu->load.value);
        pc_row_update(pc_section_row(w->cpu, "load", "Load"), text, cpu->load.value / 100,
                      PC_USAGE_WARN, PC_USAGE_CRIT);
        g_free(text);
    }
    if (cpu->has_temp) {
        char *text = g_strdup_printf("%.0f °C", cpu->temp.value);
        pc_row_update(pc_section_row(w->cpu, "temp", "Temperature"), text, pc_temp_frac(&cpu->temp),
                      PC_TEMP_WARN, PC_TEMP_CRIT);
        g_free(text);
    }
    pc_section_finish(w->cpu);
}

static void render_fans(PcWindow *w, const PcSnapshot *snap) {
    pc_section_begin(w->fans);
    for (guint i = 0; i < snap->fans->len; i++) {
        const PcFan *f = g_ptr_array_index(snap->fans, i);
        char *id = pc_fan_id(f);
        pc_options_ensure_fan(w->options, id, f->label);
        const char *name = g_hash_table_lookup(w->settings->fan_names, id);
        if (name != NULL || f->value > 0) {
            char *text = pc_format_fan(f);
            // Keyed by id: two fans can carry the same label.
            pc_row_update(pc_section_row(w->fans, id, name != NULL ? name : f->label), text, -1, 0,
                          0);
            g_free(text);
        }
        g_free(id);
    }
    pc_section_finish(w->fans);
}

static void render(PcWindow *w, const PcSnapshot *snap) {
    render_cpu(w, &snap->cpu);
    pc_gpus_update(w->gpus, snap->gpus);
    render_fans(w, snap);
    pc_memory_update(w->mem, &snap->ram);
    pc_swappiness_update(w->swappiness, snap->ram.swappiness);
    char stamp[16];
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    strftime(stamp, sizeof stamp, "%H:%M:%S", &local);
    char *text = g_strdup_printf("updated %s", stamp);
    gtk_label_set_text(GTK_LABEL(w->status), text);
    g_free(text);
}

// Runs on the main thread for every reading; takes ownership of snap.
static void on_snapshot(PcSnapshot *snap, gpointer data) {
    PcWindow *w = data;
    pc_snapshot_free(w->last);
    w->last = snap;
    render(w, snap);
}

static void apply_theme_now(gpointer data) {
    PcWindow *w = data;
    w->theme_source = 0;
    gboolean dark = w->settings->theme == PC_THEME_DARK ||
                    (w->settings->theme == PC_THEME_SYSTEM && w->system_dark);
    if (dark != w->applied_dark) { // setting it again would make GTK reload the theme for nothing
        w->applied_dark = dark;
        g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", dark, NULL);
    }
}

// A theme change restyles every widget, so it waits until the click that asked for it is over.
static void apply_theme(PcWindow *w) {
    if (w->theme_source == 0) {
        w->theme_source = g_idle_add_once(apply_theme_now, w);
    }
}

static void apply_window_state(PcWindow *w) {
    apply_theme(w);
    gboolean on = w->settings->always_on_top && pc_keep_above_supported();
    pc_keep_above_set(GTK_WINDOW(w->window), on);
    // Normal windows stay opaque; the slider only matters while the window is on top.
    gtk_widget_set_opacity(w->window, on ? w->settings->opacity / 100.0 : 1.0);
}

static void save_settings_now(gpointer data) {
    PcWindow *w = data;
    w->save_source = 0;
    pc_settings_save(w->settings, w->settings_path);
}

// Called by the options popover after any control changed. The file is written once the
// controls have been still for half a second, not for every slider step or typed letter.
static void on_options_changed(gpointer data) {
    PcWindow *w = data;
    apply_window_state(w);
    g_clear_handle_id(&w->save_source, g_source_remove);
    w->save_source = g_timeout_add_once(500, save_settings_now, w);
    if (w->last != NULL) {
        render(w, w->last); // show the change now, not at the next update
    }
}

static void on_map(GtkWidget *widget, gpointer data) {
    (void)widget;
    apply_window_state(data);
}

static void on_destroy(GtkWidget *widget, gpointer data) {
    (void)widget;
    PcWindow *w = data;
    g_cancellable_cancel(w->cancellable); // a running swap helper goes on; its result is dropped
    if (w->theme_source != 0) {
        g_source_remove(w->theme_source);
    }
    if (w->save_source != 0) { // a change is still waiting to be written
        g_source_remove(w->save_source);
        save_settings_now(w);
    }
    pc_poller_stop(w->poller); // after this the snapshot callback never runs again
    pc_snapshot_free(w->last);
    pc_options_free(w->options);
    pc_gpus_free(w->gpus);
    pc_section_free(w->cpu);
    pc_section_free(w->fans);
    pc_memory_free(w->mem);
    pc_swappiness_free(w->swappiness);
    pc_privileged_free(w->privileged);
    g_object_unref(w->cancellable);
    pc_settings_free(w->settings);
    g_free(w->settings_path);
    g_free(w);
}

static void on_close_clicked(GtkButton *button, gpointer data) {
    (void)button;
    gtk_window_destroy(GTK_WINDOW(data));
}

GtkWidget *pc_window_new(GtkApplication *app, PcSensors *sensors, double interval_seconds) {
    PcWindow *w = g_new0(PcWindow, 1);
    w->window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(w->window), "pcmon");
    gtk_window_set_default_size(GTK_WINDOW(w->window), 380, -1);

    g_object_get(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", &w->system_dark,
                 NULL);
    w->settings_path = pc_settings_default_path();
    w->settings = pc_settings_load(w->settings_path);
    w->applied_dark = w->system_dark;
    apply_theme_now(w); // before the window is shown, so there is no flash of the wrong theme
    w->cancellable = g_cancellable_new();
    w->privileged = pc_privileged_new();

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_top(root, 18);
    gtk_widget_set_margin_bottom(root, 18);
    gtk_widget_set_margin_start(root, 18);
    gtk_widget_set_margin_end(root, 18);
    gtk_window_set_child(GTK_WINDOW(w->window), root);

    w->cpu = pc_section_new(GTK_BOX(root), "CPU", "No CPU temperature sensor found");
    w->gpus = pc_gpus_new(GTK_BOX(root), w->settings);
    w->fans =
        pc_section_new(GTK_BOX(root), "Fans",
                       "No fan sensors found. Motherboard fans need a kernel driver (see README).");
    w->mem = pc_memory_new(GTK_BOX(root), w->privileged, w->cancellable);
    w->status = pc_label_new("", "dim", TRUE, FALSE);
    gtk_widget_set_margin_top(w->status, 4);
    gtk_box_append(GTK_BOX(root), w->status);

    w->swappiness = pc_swappiness_new(w->privileged, w->cancellable);
    w->options =
        pc_options_new(w->settings, pc_swappiness_widget(w->swappiness), on_options_changed, w);
    GtkWidget *close = gtk_button_new_with_label("Close");
    g_signal_connect(close, "clicked", G_CALLBACK(on_close_clicked), w->window);
    GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    GtkWidget *bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(bottom), pc_options_button(w->options));
    gtk_box_append(GTK_BOX(bottom), spacer);
    gtk_box_append(GTK_BOX(bottom), close);
    gtk_box_append(GTK_BOX(root), bottom);

    g_signal_connect(w->window, "map", G_CALLBACK(on_map), w);
    g_signal_connect(w->window, "destroy", G_CALLBACK(on_destroy), w);
    apply_window_state(w);
    w->poller = pc_poller_start(sensors, interval_seconds, on_snapshot, w);
    return w->window;
}
