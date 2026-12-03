// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for loading and saving settings.ini.

#include <string.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "core/settings.h"
#include "fixture.h"

static char *path_in(const char *root, const char *relative) {
    return g_build_filename(root, relative, NULL);
}

static void test_defaults(void) {
    PcmonSettings *s = pcmon_settings_default();
    g_assert_false(s->always_on_top);
    g_assert_cmpint(s->opacity, ==, 100);
    g_assert_cmpint(s->theme, ==, PCMON_THEME_SYSTEM);
    g_assert_true(s->show_shared_memory);
    g_assert_cmpuint(g_hash_table_size(s->fan_names), ==, 0);
    pcmon_settings_free(s);
}

static void test_missing_file_gives_defaults_quietly(void) {
    if (g_test_subprocess()) {
        char *root = pcmon_fixture_make();
        char *path = path_in(root, "settings.ini");
        PcmonSettings *s = pcmon_settings_load(path);
        g_assert_cmpint(s->opacity, ==, 100);
        g_assert_cmpuint(g_hash_table_size(s->fan_names), ==, 0);
        pcmon_settings_free(s);
        char *bad = g_strconcat(path, ".bad", NULL);
        g_assert_false(g_file_test(bad, G_FILE_TEST_EXISTS));
        g_free(bad);
        g_free(path);
        pcmon_fixture_remove(root);
        return;
    }
    g_test_trap_subprocess(NULL, 0, G_TEST_SUBPROCESS_DEFAULT);
    g_test_trap_assert_passed();
    g_test_trap_assert_stderr("");
}

static void test_save_then_load(void) {
    char *root = pcmon_fixture_make();
    char *path = path_in(root, "cfg/pcmon/settings.ini"); // the folders are created on save
    PcmonSettings *s = pcmon_settings_default();
    s->always_on_top = TRUE;
    s->opacity = 80;
    s->theme = PCMON_THEME_DARK;
    s->show_shared_memory = FALSE;
    pcmon_settings_set_fan_name(s, "nct6687/fan2", "Pump");
    pcmon_settings_set_fan_name(s, "nct6687/fan5", "Front");
    pcmon_settings_set_fan_name(s, "nct6687/fan5", ""); // removes it
    pcmon_settings_save(s, path);
    pcmon_settings_free(s);

    PcmonSettings *back = pcmon_settings_load(path);
    g_assert_true(back->always_on_top);
    g_assert_cmpint(back->opacity, ==, 80);
    g_assert_cmpint(back->theme, ==, PCMON_THEME_DARK);
    g_assert_false(back->show_shared_memory);
    g_assert_cmpuint(g_hash_table_size(back->fan_names), ==, 1);
    g_assert_cmpstr(g_hash_table_lookup(back->fan_names, "nct6687/fan2"), ==, "Pump");
    g_assert_null(g_hash_table_lookup(back->fan_names, "nct6687/fan5"));
    pcmon_settings_free(back);
    g_free(path);
    pcmon_fixture_remove(root);
}

// Fan ids hold '/', '@', '.' and ':' (see pcmon_hwmon_fans); GKeyFile must keep them as they are.
static void test_fan_ids_round_trip_as_keys(void) {
    static const char *const kNames[][2] = {
        {"nct6687/fan1", "CPU"},
        {"nct6687@nct6687.2592/fan2", "Pump"},
        {"corsaircpro@0003:1B1C:0C10.0005/fan4", "Top = case #2"},
        {"it87@hwmon7/fan3", " Rear "}, // stored trimmed
        {"fan1", "GPU"},
    };
    char *root = pcmon_fixture_make();
    char *path = path_in(root, "settings.ini");
    PcmonSettings *s = pcmon_settings_default();
    for (gsize i = 0; i < G_N_ELEMENTS(kNames); i++) {
        pcmon_settings_set_fan_name(s, kNames[i][0], kNames[i][1]);
    }
    pcmon_settings_save(s, path);
    pcmon_settings_free(s);

    char *text = NULL;
    g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
    g_assert_nonnull(strstr(text, "\ncorsaircpro@0003:1B1C:0C10.0005/fan4=Top = case #2\n"));
    g_free(text);
    PcmonSettings *back = pcmon_settings_load(path);
    g_assert_cmpuint(g_hash_table_size(back->fan_names), ==, G_N_ELEMENTS(kNames));
    for (gsize i = 0; i < G_N_ELEMENTS(kNames); i++) {
        char *expected = g_strstrip(g_strdup(kNames[i][1]));
        g_assert_cmpstr(g_hash_table_lookup(back->fan_names, kNames[i][0]), ==, expected);
        g_free(expected);
    }
    pcmon_settings_free(back);
    g_free(path);
    pcmon_fixture_remove(root);
}

static void test_theme_reads_any_case_and_ignores_junk(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "d.ini", "[window]\ntheme =  DARK \n");
    pcmon_fixture_write(root, "j.ini", "[window]\ntheme = purple\n");
    char *dark = path_in(root, "d.ini");
    char *junk = path_in(root, "j.ini");
    PcmonSettings *a = pcmon_settings_load(dark);
    PcmonSettings *b = pcmon_settings_load(junk);
    g_assert_cmpint(a->theme, ==, PCMON_THEME_DARK);
    g_assert_cmpint(b->theme, ==, PCMON_THEME_SYSTEM);
    pcmon_settings_free(a);
    pcmon_settings_free(b);
    g_free(dark);
    g_free(junk);
    pcmon_fixture_remove(root);
}

static void test_an_empty_fan_list_round_trips(void) {
    char *root = pcmon_fixture_make();
    char *path = path_in(root, "settings.ini");
    PcmonSettings *s = pcmon_settings_default();
    pcmon_settings_save(s, path);
    pcmon_settings_free(s);
    PcmonSettings *back = pcmon_settings_load(path);
    g_assert_cmpuint(g_hash_table_size(back->fan_names), ==, 0);
    pcmon_settings_free(back);
    g_free(path);
    pcmon_fixture_remove(root);
}

static void test_by_hand_edits_are_read_leniently(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "a.ini",
                        "[window]\nalways_on_top = Yes\nopacity = 5\n[display]\n"
                        "show_shared_memory = off\n[fans]\nfan3 =   Side  \nfan4 =\n");
    char *path = path_in(root, "a.ini");
    PcmonSettings *s = pcmon_settings_load(path);
    g_assert_true(s->always_on_top);
    g_assert_cmpint(s->opacity, ==, PCMON_MIN_OPACITY); // clamped up
    g_assert_false(s->show_shared_memory);
    g_assert_cmpuint(g_hash_table_size(s->fan_names), ==, 1); // empty name = no name
    g_assert_cmpstr(g_hash_table_lookup(s->fan_names, "fan3"), ==, "Side");
    pcmon_settings_free(s);
    g_free(path);

    pcmon_fixture_write(root, "b.ini", "[window]\nopacity = lots\nalways_on_top = maybe\n");
    path = path_in(root, "b.ini");
    s = pcmon_settings_load(path);
    g_assert_cmpint(s->opacity, ==, 100);
    g_assert_false(s->always_on_top);
    g_assert_cmpuint(g_hash_table_size(s->fan_names), ==, 0); // no [fans] group: no names
    pcmon_settings_free(s);
    g_free(path);

    pcmon_fixture_write(root, "c.ini", "[window]\nopacity = 250\n");
    path = path_in(root, "c.ini");
    s = pcmon_settings_load(path);
    g_assert_cmpint(s->opacity, ==, 100); // clamped down
    pcmon_settings_free(s);
    g_free(path);
    pcmon_fixture_remove(root);
}

// One line without '=' makes GKeyFile reject the whole file. The NUL and 0xff bytes check that
// the copy is byte for byte.
static const char kMalformed[] = "[window]\nopacity = 60\n[fans]\nnct6687/fan1 = CPU\nfan2 Pump\n"
                                 "\0\xff tail\n";

static void check_file_holds(const char *path, const char *bytes, gsize length) {
    char *text = NULL;
    gsize text_length = 0;
    g_assert_true(g_file_get_contents(path, &text, &text_length, NULL));
    g_assert_cmpmem(text, text_length, bytes, length);
    g_free(text);
}

static void test_a_malformed_file_is_kept_as_bad(void) {
    if (g_test_subprocess()) {
        char *root = pcmon_fixture_make();
        char *path = path_in(root, "settings.ini");
        char *bad = g_strconcat(path, ".bad", NULL);
        g_assert_true(g_file_set_contents(path, kMalformed, sizeof kMalformed - 1, NULL));
        g_assert_true(g_file_set_contents(bad, "an older copy\n", -1, NULL)); // gets replaced
        PcmonSettings *s = pcmon_settings_load(path);
        g_assert_cmpint(s->opacity, ==, 100);
        g_assert_cmpuint(g_hash_table_size(s->fan_names), ==, 0);
        pcmon_settings_free(s);
        check_file_holds(bad, kMalformed, sizeof kMalformed - 1);
        check_file_holds(path, kMalformed, sizeof kMalformed - 1); // loading leaves it alone
        g_free(bad);
        g_free(path);
        pcmon_fixture_remove(root);
        return;
    }
    g_test_trap_subprocess(NULL, 0, G_TEST_SUBPROCESS_DEFAULT);
    g_test_trap_assert_passed();
    g_test_trap_assert_stderr("pcmon: cannot load */settings.ini: *fan2 Pump*. Using default "
                              "settings; the file was copied to */settings.ini.bad\n");
    g_test_trap_assert_stderr_unmatched("*\n?*"); // one line only
}

static void test_an_unreadable_file_gives_defaults(void) {
    if (g_test_subprocess()) {
        char *root = pcmon_fixture_make();
        char *path = path_in(root, "settings.ini");
        g_assert_cmpint(g_mkdir(path, 0755), ==, 0); // exists, but cannot be read as a file
        PcmonSettings *s = pcmon_settings_load(path);
        g_assert_cmpint(s->opacity, ==, 100);
        pcmon_settings_free(s);
        char *bad = g_strconcat(path, ".bad", NULL);
        g_assert_false(g_file_test(bad, G_FILE_TEST_EXISTS)); // nothing to copy
        g_free(bad);
        g_free(path);
        pcmon_fixture_remove(root);
        return;
    }
    g_test_trap_subprocess(NULL, 0, G_TEST_SUBPROCESS_DEFAULT);
    g_test_trap_assert_passed();
    g_test_trap_assert_stderr("pcmon: cannot load */settings.ini: *. Using default settings\n");
    g_test_trap_assert_stderr_unmatched("*\n?*");
}

static void test_default_path(void) {
    char *p = pcmon_settings_default_path();
    g_assert_true(g_str_has_suffix(p, "/pcmon/settings.ini"));
    g_free(p);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/settings/defaults", test_defaults);
    g_test_add_func("/settings/missing_file_gives_defaults",
                    test_missing_file_gives_defaults_quietly);
    g_test_add_func("/settings/save_then_load", test_save_then_load);
    g_test_add_func("/settings/fan_ids_round_trip", test_fan_ids_round_trip_as_keys);
    g_test_add_func("/settings/theme", test_theme_reads_any_case_and_ignores_junk);
    g_test_add_func("/settings/empty_fan_list", test_an_empty_fan_list_round_trips);
    g_test_add_func("/settings/by_hand_edits", test_by_hand_edits_are_read_leniently);
    g_test_add_func("/settings/malformed_file_is_kept", test_a_malformed_file_is_kept_as_bad);
    g_test_add_func("/settings/unreadable_file", test_an_unreadable_file_gives_defaults);
    g_test_add_func("/settings/default_path", test_default_path);
    return g_test_run();
}
