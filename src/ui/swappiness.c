// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Shows vm.swappiness and applies a new value, kept after a restart or not, through the helper.

#include "ui/swappiness.h"

#include "core/swapplan.h"
#include "ui/label.h"

#define KERNEL_DEFAULT 60

struct PcSwappiness {
    const PcPrivileged *privileged;
    GCancellable *cancellable;
    GtkWidget *box;
    GtkWidget *spin;
    GtkWidget *apply;
    GtkWidget *persist;
    GtkWidget *result;
    int shown;         // the system's value as last read, or -1
    gboolean edited;   // the user changed the box since it showed the system's value
    gboolean syncing;  // the box is being set from a reading, not by the user
    gboolean running;  // Apply is waiting for the helper
    int applying;      // the value being applied
    gboolean persists; // ... and whether it is kept after a restart
};

static void show_result(PcSwappiness *s, const char *text) {
    gtk_label_set_text(GTK_LABEL(s->result), text);
    gtk_widget_set_visible(s->result, TRUE);
}

static void refresh(PcSwappiness *s) {
    const char *why = pc_privileged_unavailable(s->privileged);
    gtk_widget_set_sensitive(s->apply, why == NULL && !s->running);
    gtk_widget_set_tooltip_text(s->apply, s->running ? "Applying…" : why);
}

static void on_value_changed(GtkSpinButton *spin, gpointer data) {
    (void)spin;
    PcSwappiness *s = data;
    if (!s->syncing) {
        s->edited = TRUE;
    }
}

static void on_applied(const char *error, gpointer data) {
    PcSwappiness *s = data;
    s->running = FALSE;
    if (error == NULL) {
        s->edited = FALSE; // follow the system's value again, which is now this one
        char *text =
            s->persists ? g_strdup_printf("Swappiness is %d now, also after a restart", s->applying)
                        : g_strdup_printf("Swappiness is %d until the next restart", s->applying);
        show_result(s, text);
        g_free(text);
    } else {
        show_result(s, error);
    }
    refresh(s);
}

static void on_apply_clicked(GtkButton *button, gpointer data) {
    (void)button;
    PcSwappiness *s = data;
    gtk_spin_button_update(GTK_SPIN_BUTTON(s->spin)); // a typed value not yet confirmed
    s->applying = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(s->spin));
    s->persists = gtk_check_button_get_active(GTK_CHECK_BUTTON(s->persist));
    s->running = TRUE;
    show_result(s, "Applying…");
    refresh(s);
    char value[8];
    g_snprintf(value, sizeof value, "%d", s->applying);
    // Unticked, the helper removes an earlier persisted value, so it cannot return at boot.
    const char *args[] = {"swappiness", value, s->persists ? "--persist" : "--no-persist", NULL};
    pc_privileged_run(s->privileged, args, s->cancellable, on_applied, s);
}

PcSwappiness *pc_swappiness_new(const PcPrivileged *privileged, GCancellable *cancellable) {
    PcSwappiness *s = g_new0(PcSwappiness, 1);
    s->privileged = privileged;
    s->cancellable = cancellable;
    s->shown = -1;

    GtkWidget *label = pc_label_new("Swappiness", NULL, FALSE, FALSE);
    gtk_widget_set_hexpand(label, TRUE);
    s->spin = gtk_spin_button_new_with_range(0, PC_SWAPPINESS_MAX, 1);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s->spin), TRUE);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s->spin), KERNEL_DEFAULT); // until a reading
    s->apply = gtk_button_new_with_label("Apply");
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(row), label);
    gtk_box_append(GTK_BOX(row), s->spin);
    gtk_box_append(GTK_BOX(row), s->apply);

    GtkWidget *hint = pc_label_new("How readily the kernel moves memory to swap, 0 to 200 (60 by "
                                   "default). Apply asks for your password.",
                                   "dim", TRUE, FALSE);
    gtk_label_set_max_width_chars(GTK_LABEL(hint), 38);
    s->persist = gtk_check_button_new_with_label("Keep after restart");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(s->persist),
                                g_file_test(PC_SWAPPINESS_CONF, G_FILE_TEST_EXISTS));
    gtk_widget_set_tooltip_text(s->persist, "Ticked, Apply also writes " PC_SWAPPINESS_CONF
                                            "; unticked, Apply removes that file");
    s->result = pc_label_new("", "dim", TRUE, FALSE);
    gtk_label_set_max_width_chars(GTK_LABEL(s->result), 38);
    gtk_widget_set_visible(s->result, FALSE);

    s->box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_append(GTK_BOX(s->box), row);
    gtk_box_append(GTK_BOX(s->box), hint);
    gtk_box_append(GTK_BOX(s->box), s->persist);
    gtk_box_append(GTK_BOX(s->box), s->result);
    // Connected after the value is set: the default is not an edit.
    g_signal_connect(s->spin, "value-changed", G_CALLBACK(on_value_changed), s);
    g_signal_connect(s->apply, "clicked", G_CALLBACK(on_apply_clicked), s);
    refresh(s);
    return s;
}

GtkWidget *pc_swappiness_widget(const PcSwappiness *swappiness) {
    return swappiness->box;
}

void pc_swappiness_update(PcSwappiness *swappiness, PcOpt current) {
    PcSwappiness *s = swappiness;
    // Only a changed value is put in the box, so a reading never overwrites what the user is
    // typing; nor one they changed and have not applied yet.
    if (!current.set || s->running || (int)current.value == s->shown) {
        return;
    }
    s->shown = (int)current.value;
    if (!s->edited) {
        s->syncing = TRUE;
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(s->spin), s->shown);
        s->syncing = FALSE;
    }
}

void pc_swappiness_free(PcSwappiness *swappiness) {
    g_free(swappiness);
}
