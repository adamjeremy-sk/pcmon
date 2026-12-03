// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for reading the temperatures and fans of a hwmon directory.

#include <glib.h>

#include "core/hwmon.h"
#include "fixture.h"

static char *hwmon_dir(const char *root, const char *name) {
    return g_build_filename(root, "sys", "class", "hwmon", name, NULL);
}

static void test_temps_have_labels_and_limits(void) {
    char *root = pcmon_fixture_make();
    char *dir = hwmon_dir(root, "hwmon1");
    GPtrArray *temps = pcmon_hwmon_temps(dir);
    g_assert_cmpuint(temps->len, ==, 2);
    const PcmonTemp *package = g_ptr_array_index(temps, 0);
    g_assert_cmpstr(package->label, ==, "Package id 0");
    g_assert_cmpfloat(package->value, ==, 33.0);
    g_assert_true(package->crit.set);
    g_assert_cmpfloat(package->crit.value, ==, 100.0); // crit wins over max
    const PcmonTemp *core = g_ptr_array_index(temps, 1);
    g_assert_cmpstr(core->label, ==, "Core 0");
    g_assert_true(core->crit.set);
    g_assert_cmpfloat(core->crit.value, ==, 80.0); // crit is 0, so max is used
    g_ptr_array_unref(temps);
    g_free(dir);
    pcmon_fixture_remove(root);
}

static void test_temp_without_label_or_limit(void) {
    char *root = pcmon_fixture_make();
    char *dir = hwmon_dir(root, "hwmon3");
    GPtrArray *temps = pcmon_hwmon_temps(dir);
    g_assert_cmpuint(temps->len, ==, 1);
    const PcmonTemp *t = g_ptr_array_index(temps, 0);
    g_assert_cmpstr(t->label, ==, "temp1");
    g_assert_cmpfloat(t->value, ==, 38.5);
    g_assert_false(t->crit.set);
    g_ptr_array_unref(temps);
    g_free(dir);
    pcmon_fixture_remove(root);
}

static const PcmonFan *fan_at(const GPtrArray *fans, guint index) {
    return g_ptr_array_index((GPtrArray *)fans, index);
}

static void test_fans_with_prefix_and_labels(void) {
    char *root = pcmon_fixture_make();
    char *dir = hwmon_dir(root, "hwmon3");
    GPtrArray *fans = pcmon_hwmon_fans(dir, "nct6687");
    g_assert_cmpuint(fans->len, ==, 4);
    const PcmonFan *first = fan_at(fans, 0);
    g_assert_cmpstr(first->label, ==, "nct6687 fan1");
    g_assert_cmpstr(first->id, ==, "nct6687/fan1");
    g_assert_cmpfloat(first->value, ==, 858.0);
    g_assert_false(first->percent);
    const PcmonFan *labelled = fan_at(fans, 3);
    g_assert_cmpstr(labelled->label, ==, "nct6687 Top case");
    g_assert_cmpstr(labelled->id, ==, "nct6687/fan7"); // from fan7_input, not the label
    g_ptr_array_unref(fans);
    // Without a prefix (a GPU's own hwmon), the id is just "fanN".
    fans = pcmon_hwmon_fans(dir, "");
    g_assert_cmpstr(fan_at(fans, 1)->label, ==, "fan2");
    g_assert_cmpstr(fan_at(fans, 1)->id, ==, "fan2");
    g_assert_cmpstr(fan_at(fans, 3)->label, ==, "Top case");
    g_assert_cmpstr(fan_at(fans, 3)->id, ==, "fan7");
    g_ptr_array_unref(fans);
    fans = pcmon_hwmon_fans(dir, NULL);
    g_assert_cmpstr(fan_at(fans, 0)->id, ==, "fan1");
    g_ptr_array_unref(fans);
    g_free(dir);
    pcmon_fixture_remove(root);
}

// Labels such as these used to give the keys "Fan", "2" and "#1"; ids ignore labels.
static void test_labelled_fans_get_ids_from_file_names(void) {
    char *root = g_dir_make_tmp("pcmon-hwmon-XXXXXX", NULL);
    pcmon_fixture_write(root, "dell/fan1_input", "2100\n");
    pcmon_fixture_write(root, "dell/fan1_label", "Processor Fan\n");
    pcmon_fixture_write(root, "dell/fan2_input", "0\n");
    pcmon_fixture_write(root, "dell/fan2_label", "Video Fan\n");
    pcmon_fixture_write(root, "dell/fan_input", "100\n");  // no number: not a fan input
    pcmon_fixture_write(root, "dell/fanX_input", "100\n"); // the same
    pcmon_fixture_write(root, "asus/fan3_input", "900\n"); // the label's number is not the file's
    pcmon_fixture_write(root, "asus/fan3_label", "Chassis Fan 2\n");
    pcmon_fixture_write(root, "nct/fan1_input", "1200\n");
    pcmon_fixture_write(root, "nct/fan1_label", "System Fan #1\n");
    char *dell = g_build_filename(root, "dell", NULL);
    char *asus = g_build_filename(root, "asus", NULL);
    char *nct = g_build_filename(root, "nct", NULL);

    GPtrArray *fans = pcmon_hwmon_fans(dell, "dell_smm");
    g_assert_cmpuint(fans->len, ==, 2);
    g_assert_cmpstr(fan_at(fans, 0)->label, ==, "dell_smm Processor Fan");
    g_assert_cmpstr(fan_at(fans, 0)->id, ==, "dell_smm/fan1");
    g_assert_cmpstr(fan_at(fans, 1)->id, ==, "dell_smm/fan2");
    g_ptr_array_unref(fans);
    fans = pcmon_hwmon_fans(asus, "asus_wmi_sensors");
    g_assert_cmpstr(fan_at(fans, 0)->label, ==, "asus_wmi_sensors Chassis Fan 2");
    g_assert_cmpstr(fan_at(fans, 0)->id, ==, "asus_wmi_sensors/fan3");
    g_ptr_array_unref(fans);
    fans = pcmon_hwmon_fans(nct, "nct6687");
    g_assert_cmpstr(fan_at(fans, 0)->label, ==, "nct6687 System Fan #1");
    g_assert_cmpstr(fan_at(fans, 0)->id, ==, "nct6687/fan1");
    g_ptr_array_unref(fans);
    // Characters a settings.ini key cannot hold never reach an id; the label keeps them.
    fans = pcmon_hwmon_fans(nct, " we[i]rd=#chip ");
    g_assert_cmpstr(fan_at(fans, 0)->label, ==, "we[i]rd=#chip  System Fan #1");
    g_assert_cmpstr(fan_at(fans, 0)->id, ==, "we_i_rd__chip/fan1");
    g_ptr_array_unref(fans);

    g_free(dell);
    g_free(asus);
    g_free(nct);
    pcmon_fixture_remove(root);
}

static void test_missing_directory_is_empty(void) {
    GPtrArray *temps = pcmon_hwmon_temps("/this/does/not/exist");
    GPtrArray *fans = pcmon_hwmon_fans("/this/does/not/exist", "x");
    g_assert_cmpuint(temps->len, ==, 0);
    g_assert_cmpuint(fans->len, ==, 0);
    g_ptr_array_unref(temps);
    g_ptr_array_unref(fans);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/hwmon/temps_have_labels_and_limits", test_temps_have_labels_and_limits);
    g_test_add_func("/hwmon/temp_without_label_or_limit", test_temp_without_label_or_limit);
    g_test_add_func("/hwmon/fans_with_prefix_and_labels", test_fans_with_prefix_and_labels);
    g_test_add_func("/hwmon/labelled_fan_ids", test_labelled_fans_get_ids_from_file_names);
    g_test_add_func("/hwmon/missing_directory_is_empty", test_missing_directory_is_empty);
    return g_test_run();
}
