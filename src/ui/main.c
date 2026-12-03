// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Program entry point: command line options and the GtkApplication.

#include <gtk/gtk.h>
#include <math.h>

#include "core/sensors.h"
#include "ui/poller.h"
#include "ui/style.h"
#include "ui/window.h"

#define APP_ID "io.github.adamjeremy_sk.Pcmon"

static double option_interval = 1.0;
static char *option_root = NULL;

static const GOptionEntry entries[] = {
    {"interval", 0, 0, G_OPTION_ARG_DOUBLE, &option_interval, "Seconds between updates (default 1)",
     "SECONDS"},
    // Hidden: read a fake /sys and /proc tree instead of the real ones, for testing.
    {"root", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &option_root, NULL, "DIR"},
    {NULL, 0, 0, 0, NULL, NULL, NULL},
};

// Runs after the options are parsed and before the application starts: a bad --interval ends
// the program here, before any window opens. Returns -1 to go on, or the exit status.
static gint on_handle_local_options(GApplication *app, GVariantDict *options, gpointer data) {
    (void)app;
    (void)options;
    (void)data;
    if (!isfinite(option_interval) || option_interval > PCMON_POLLER_MAX_INTERVAL) {
        g_printerr("pcmon: --interval must be a number of seconds up to %.0f (got %g)\n",
                   PCMON_POLLER_MAX_INTERVAL, option_interval);
        return 2;
    }
    if (option_interval < PCMON_POLLER_MIN_INTERVAL) {
        option_interval = PCMON_POLLER_MIN_INTERVAL;
    }
    return -1;
}

static void on_activate(GApplication *app, gpointer data) {
    (void)data;
    GList *windows = gtk_application_get_windows(GTK_APPLICATION(app));
    if (windows != NULL) {
        gtk_window_present(GTK_WINDOW(windows->data)); // a second launch raises the first window
        return;
    }
    gtk_window_set_default_icon_name("pcmon"); // lets the taskbar pair the window with its icon
    pcmon_style_install();
    PcmonSensors *sensors = pcmon_sensors_new(option_root != NULL ? option_root : "/");
    gtk_window_present(
        GTK_WINDOW(pcmon_window_new(GTK_APPLICATION(app), sensors, option_interval)));
}

int main(int argc, char **argv) {
    g_set_prgname("pcmon");
    g_set_application_name("pcmon");
    GtkApplication *app = gtk_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);
    g_application_add_main_option_entries(G_APPLICATION(app), entries);
    g_signal_connect(app, "handle-local-options", G_CALLBACK(on_handle_local_options), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
    int status = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    g_free(option_root);
    return status;
}
