// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads the temp*_input and fan*_input files of a hwmon directory.

#include "core/hwmon.h"

#include <string.h>

#include "core/fsread.h"

// The text of dir/<prefix><index><suffix>, or NULL.
static char *read_indexed(const char *dir, const char *prefix, int index, const char *suffix) {
    char *name = g_strdup_printf("%s%d%s", prefix, index, suffix);
    char *path = g_build_filename(dir, name, NULL);
    char *text = pcmon_read_text(path);
    g_free(path);
    g_free(name);
    return text;
}

static gboolean read_indexed_int(const char *dir, const char *prefix, int index, const char *suffix,
                                 gint64 *out) {
    char *text = read_indexed(dir, prefix, index, suffix);
    gboolean ok = pcmon_parse_int(text, out);
    g_free(text);
    return ok;
}

// Label from <prefix><index>_label, or "<prefix><index>" when there is none or it is empty.
static char *label_or_default(const char *dir, const char *prefix, int index) {
    char *label = read_indexed(dir, prefix, index, "_label");
    if (label != NULL && label[0] != '\0') {
        return label;
    }
    g_free(label);
    return g_strdup_printf("%s%d", prefix, index);
}

GPtrArray *pcmon_hwmon_temps(const char *dir) {
    GPtrArray *out = pcmon_temp_array_new();
    GPtrArray *paths = pcmon_glob_dir(dir, "temp*_input");
    for (guint i = 0; i < paths->len; i++) {
        const char *path = g_ptr_array_index(paths, i);
        int index = pcmon_tail_number(path);
        gint64 milli;
        if (!pcmon_read_int(path, &milli)) {
            continue;
        }
        gint64 crit = 0;
        gboolean have = read_indexed_int(dir, "temp", index, "_crit", &crit) && crit != 0;
        if (!have) {
            have = read_indexed_int(dir, "temp", index, "_max", &crit) && crit != 0;
        }
        char *label = label_or_default(dir, "temp", index);
        PcmonTemp *t =
            pcmon_temp_new(label, milli / 1000.0, have ? pcmon_some(crit / 1000.0) : pcmon_none());
        g_free(label);
        g_ptr_array_add(out, t);
    }
    g_ptr_array_unref(paths);
    return out;
}

// N of a ".../fanN_input" path, or -1 when the file name is not of that form.
static int fan_input_index(const char *path) {
    char *base = g_path_get_basename(path);
    const char *digits = base + strlen("fan"); // the glob already matched "fan*_input"
    char *end = NULL;
    gint64 n = g_ascii_strtoll(digits, &end, 10);
    int index =
        g_ascii_isdigit(digits[0]) && g_str_equal(end, "_input") && n <= G_MAXINT ? (int)n : -1;
    g_free(base);
    return index;
}

// GKeyFile refuses keys holding '=', '[' or ']', reads a line starting with '#' as a comment and
// breaks on control characters. Kernel names never hold them; should one, it becomes '_'.
static void make_key_safe(char *key) {
    for (char *p = key; *p != '\0'; p++) {
        if (strchr("=[]#", *p) != NULL || g_ascii_iscntrl(*p)) {
            *p = '_';
        }
    }
}

GPtrArray *pcmon_hwmon_fans(const char *dir, const char *prefix) {
    gboolean prefixed = prefix != NULL && prefix[0] != '\0';
    char *key = g_strstrip(g_strdup(prefixed ? prefix : ""));
    make_key_safe(key);
    GPtrArray *out = pcmon_fan_array_new();
    GPtrArray *paths = pcmon_glob_dir(dir, "fan*_input");
    for (guint i = 0; i < paths->len; i++) {
        const char *path = g_ptr_array_index(paths, i);
        int index = fan_input_index(path);
        gint64 rpm;
        if (index < 0 || !pcmon_read_int(path, &rpm)) {
            continue;
        }
        char *label = label_or_default(dir, "fan", index);
        char *full = prefixed ? g_strdup_printf("%s %s", prefix, label) : g_strdup(label);
        g_strstrip(full);
        PcmonFan *fan = pcmon_fan_new(full, (double)rpm, FALSE);
        // The number comes from the file name: labels are free text and can repeat.
        fan->id = key[0] != '\0' ? g_strdup_printf("%s/fan%d", key, index)
                                 : g_strdup_printf("fan%d", index);
        g_ptr_array_add(out, fan);
        g_free(full);
        g_free(label);
    }
    g_ptr_array_unref(paths);
    g_free(key);
    return out;
}
