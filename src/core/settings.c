// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads and writes settings.ini with GKeyFile.

#include "core/settings.h"

#include <glib/gstdio.h>

#include "core/fsread.h"

PcmonSettings *pcmon_settings_default(void) {
    PcmonSettings *s = g_new0(PcmonSettings, 1);
    s->always_on_top = FALSE;
    s->opacity = 100;
    s->show_shared_memory = TRUE;
    s->theme = PCMON_THEME_SYSTEM;
    s->fan_names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    return s;
}

void pcmon_settings_free(PcmonSettings *settings) {
    if (settings == NULL) {
        return;
    }
    g_hash_table_unref(settings->fan_names);
    g_free(settings);
}

void pcmon_settings_set_fan_name(PcmonSettings *settings, const char *fan_id, const char *name) {
    char *trimmed = g_strstrip(g_strdup(name != NULL ? name : ""));
    if (trimmed[0] == '\0') {
        g_hash_table_remove(settings->fan_names, fan_id);
        g_free(trimmed);
    } else {
        g_hash_table_replace(settings->fan_names, g_strdup(fan_id), trimmed);
    }
}

static gboolean truthy(const char *text) {
    char *copy = g_strstrip(g_strdup(text));
    char *low = g_ascii_strdown(copy, -1);
    gboolean yes = g_str_equal(low, "1") || g_str_equal(low, "true") || g_str_equal(low, "yes") ||
                   g_str_equal(low, "on");
    g_free(low);
    g_free(copy);
    return yes;
}

static gboolean get_bool(GKeyFile *kf, const char *group, const char *key, gboolean fallback) {
    char *text = g_key_file_get_string(kf, group, key, NULL);
    gboolean value = text != NULL ? truthy(text) : fallback;
    g_free(text);
    return value;
}

static int get_int(GKeyFile *kf, const char *group, const char *key, int fallback) {
    char *text = g_key_file_get_string(kf, group, key, NULL);
    gint64 value;
    int result = (text != NULL && pcmon_parse_int(text, &value))
                     ? (int)CLAMP(value, -1000000, 1000000)
                     : fallback;
    g_free(text);
    return result;
}

static const char *const kThemeNames[] = {"system", "light", "dark"};

static PcmonTheme get_theme(GKeyFile *kf) {
    char *text = g_key_file_get_string(kf, "window", "theme", NULL);
    PcmonTheme theme = PCMON_THEME_SYSTEM;
    if (text != NULL) {
        char *low = g_ascii_strdown(g_strstrip(text), -1);
        for (guint i = 0; i < G_N_ELEMENTS(kThemeNames); i++) {
            if (g_str_equal(low, kThemeNames[i])) {
                theme = (PcmonTheme)i;
            }
        }
        g_free(low);
    }
    g_free(text);
    return theme;
}

// Takes the values from a parsed file; a missing or unreadable value keeps its default.
static void read_values(PcmonSettings *s, GKeyFile *kf) {
    s->always_on_top = get_bool(kf, "window", "always_on_top", FALSE);
    s->opacity = CLAMP(get_int(kf, "window", "opacity", 100), PCMON_MIN_OPACITY, 100);
    s->theme = get_theme(kf);
    s->show_shared_memory = get_bool(kf, "display", "show_shared_memory", TRUE);
    gsize count = 0;
    char **keys = g_key_file_get_keys(kf, "fans", &count, NULL);
    for (gsize i = 0; keys != NULL && i < count; i++) {
        char *value = g_key_file_get_string(kf, "fans", keys[i], NULL);
        pcmon_settings_set_fan_name(s, keys[i], value);
        g_free(value);
    }
    g_strfreev(keys);
}

// Copies the bytes of from to to (replacing it). FALSE when either step fails.
static gboolean copy_file(const char *from, const char *to) {
    char *bytes = NULL;
    gsize length = 0;
    gboolean ok = g_file_get_contents(from, &bytes, &length, NULL) &&
                  g_file_set_contents(to, bytes, (gssize)length, NULL);
    g_free(bytes);
    return ok;
}

PcmonSettings *pcmon_settings_load(const char *path) {
    g_return_val_if_fail(path != NULL, pcmon_settings_default());
    PcmonSettings *s = pcmon_settings_default();
    GKeyFile *kf = g_key_file_new();
    GError *error = NULL;
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, &error)) {
        read_values(s, kf);
    } else if (!g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
        // GKeyFile rejects the whole file for one bad line, and the next change of an option
        // saves over it, so keep a copy and say where it is.
        char *bad = g_strconcat(path, ".bad", NULL);
        if (copy_file(path, bad)) {
            g_printerr("pcmon: cannot load %s: %s. Using default settings; the file was copied "
                       "to %s\n",
                       path, error->message, bad);
        } else {
            g_printerr("pcmon: cannot load %s: %s. Using default settings\n", path, error->message);
        }
        g_free(bad);
    }
    g_clear_error(&error);
    g_key_file_free(kf);
    return s;
}

static int compare_keys(gconstpointer a, gconstpointer b) {
    return g_strcmp0(*(const char *const *)a, *(const char *const *)b);
}

void pcmon_settings_save(const PcmonSettings *settings, const char *path) {
    GKeyFile *kf = g_key_file_new();
    g_key_file_set_string(kf, "window", "always_on_top",
                          settings->always_on_top ? "true" : "false");
    g_key_file_set_string(kf, "window", "theme", kThemeNames[settings->theme]);
    char *opacity = g_strdup_printf("%d", settings->opacity);
    g_key_file_set_string(kf, "window", "opacity", opacity);
    g_free(opacity);
    g_key_file_set_string(kf, "display", "show_shared_memory",
                          settings->show_shared_memory ? "true" : "false");
    GPtrArray *keys = g_ptr_array_new();
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, settings->fan_names);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        g_ptr_array_add(keys, key);
    }
    g_ptr_array_sort(keys, compare_keys);
    for (guint i = 0; i < keys->len; i++) {
        const char *k = g_ptr_array_index(keys, i);
        g_key_file_set_string(kf, "fans", k, g_hash_table_lookup(settings->fan_names, k));
    }
    g_ptr_array_unref(keys);

    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
    char *data = g_key_file_to_data(kf, NULL, NULL);
    g_file_set_contents(path, data, -1, NULL);
    g_free(data);
    g_key_file_free(kf);
}

char *pcmon_settings_default_path(void) {
    return g_build_filename(g_get_user_config_dir(), "pcmon", "settings.ini", NULL);
}
