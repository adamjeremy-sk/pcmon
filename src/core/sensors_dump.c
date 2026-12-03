// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The pcmon-sensors tool: prints every sensor that was found as JSON; makes and loads captures.

#include <stdio.h>
#include <string.h>

#include "core/capture.h"
#include "core/json.h"
#include "core/sensors.h"

static const char kUsage[] =
    "Usage: pcmon-sensors [ROOT]                 print every sensor pcmon finds, as JSON\n"
    "       pcmon-sensors --capture FILE [ROOT]  save the files pcmon reads to one text file\n"
    "       pcmon-sensors --load FILE DIR        turn a capture back into a folder, DIR\n"
    "ROOT is / (the default) or a folder holding sys/ and proc/, such as a loaded capture.\n";

static int print_json(const char *root) {
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);
    char *json = pcmon_snapshot_to_json(snap);
    fputs(json, stdout);
    g_free(json);
    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    return 0;
}

// Prints the outcome of a --capture or --load: done, or the error. The exit status.
static int report(gboolean ok, GError *error, const char *done) {
    if (!ok) {
        fprintf(stderr, "pcmon-sensors: %s\n", error->message);
        g_error_free(error);
        return 1;
    }
    fprintf(stderr, "pcmon-sensors: %s\n", done);
    return 0;
}

int main(int argc, char **argv) {
    const char *option = argc > 1 ? argv[1] : "";
    GError *error = NULL;
    if (strcmp(option, "--capture") == 0 && (argc == 3 || argc == 4)) {
        gboolean ok = pcmon_capture_write(argc == 4 ? argv[3] : "/", argv[2], &error);
        char *done = g_strdup_printf("wrote %s", argv[2]);
        int status = report(ok, error, done);
        g_free(done);
        return status;
    }
    if (strcmp(option, "--load") == 0 && argc == 4) {
        gboolean ok = pcmon_capture_load(argv[2], argv[3], &error);
        char *done = g_strdup_printf("loaded %s into %s; see it with: pcmon-sensors %s", argv[2],
                                     argv[3], argv[3]);
        int status = report(ok, error, done);
        g_free(done);
        return status;
    }
    if (strcmp(option, "--help") == 0 || strcmp(option, "-h") == 0) {
        fputs(kUsage, stdout);
        return 0;
    }
    if (argc > 2 || option[0] == '-') {
        fputs(kUsage, stderr);
        return 2;
    }
    return print_json(argc > 1 ? argv[1] : "/");
}
