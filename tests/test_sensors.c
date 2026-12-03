// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the whole snapshot (CPU, GPUs, system fans, RAM) and its JSON text.

#include <locale.h>
#include <math.h>
#include <string.h>

#include <glib.h>

#include "core/json.h"
#include "core/sensors.h"
#include "fixture.h"

static const PcmonFan *fan_at(const GPtrArray *fans, guint index) {
    return g_ptr_array_index((GPtrArray *)fans, index);
}

static const PcmonGpu *gpu_by_vendor(const PcmonSnapshot *snap, const char *vendor) {
    for (guint i = 0; i < snap->gpus->len; i++) {
        const PcmonGpu *gpu = g_ptr_array_index(snap->gpus, i);
        if (g_strcmp0(gpu->vendor, vendor) == 0) {
            return gpu;
        }
    }
    return NULL;
}

static void test_snapshot_of_the_fixture_machine(void) {
    char *root = pcmon_fixture_make();
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);

    g_assert_cmpstr(snap->cpu.name, ==, "12th Gen Intel(R) Core(TM) i5-12600K");
    g_assert_true(snap->cpu.has_temp);
    g_assert_cmpstr(snap->cpu.temp.label, ==, "Package id 0");
    g_assert_false(snap->cpu.load.set); // /proc/stat does not change in a fake tree

    g_assert_cmpuint(snap->gpus->len, ==, 2);

    // The AMD GPU's fan belongs to the GPU, so it is not a system fan. The chip without a
    // name file is listed under the folder's name. The stopped fan is still reported.
    g_assert_cmpuint(snap->fans->len, ==, 5);
    g_assert_cmpstr(fan_at(snap->fans, 0)->label, ==, "nct6687 fan1");
    g_assert_cmpfloat(fan_at(snap->fans, 1)->value, ==, 0.0);
    g_assert_cmpstr(fan_at(snap->fans, 4)->label, ==, "hwmon11 fan1");
    // Two chips with a fan1 give two different ids; a labelled fan keeps its fanN id.
    g_assert_cmpstr(fan_at(snap->fans, 0)->id, ==, "nct6687/fan1");
    g_assert_cmpstr(fan_at(snap->fans, 3)->label, ==, "nct6687 Top case");
    g_assert_cmpstr(fan_at(snap->fans, 3)->id, ==, "nct6687/fan7");
    g_assert_cmpstr(fan_at(snap->fans, 4)->id, ==, "hwmon11/fan1");
    // A GPU's own fans have no chip prefix.
    const PcmonGpu *amd = gpu_by_vendor(snap, "AMD");
    g_assert_nonnull(amd);
    g_assert_cmpuint(amd->fans->len, ==, 1);
    g_assert_cmpstr(fan_at(amd->fans, 0)->label, ==, "fan1");
    g_assert_cmpstr(fan_at(amd->fans, 0)->id, ==, "fan1");

    g_assert_true(snap->ram.present);
    g_assert_cmpfloat(snap->ram.total, ==, 32575916.0 * 1024);
    g_assert_cmpfloat(snap->ram.used, ==, (32575916.0 - 20000000.0) * 1024);

    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

#define NCT_DEV "sys/devices/platform/nct6687.2592"

// A second fan chip called nct6687 (the fixture's hwmon3 is one): both get their device in the
// id, and hwmon3, which has no device link, its folder name. A chip that shares a name only with
// chips without fans keeps the plain name.
static void test_chips_sharing_a_name_get_their_device_in_the_id(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, NCT_DEV "/hwmon/hwmon20/name", "nct6687\n");
    pcmon_fixture_write(root, NCT_DEV "/hwmon/hwmon20/fan1_input", "900\n");
    pcmon_fixture_link(root, NCT_DEV "/hwmon/hwmon20/device", "../..");
    pcmon_fixture_link(root, "sys/class/hwmon/hwmon20",
                       "../../devices/platform/nct6687.2592/hwmon/hwmon20");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon21/name", "it87\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon21/temp1_input", "30000\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon22/name", "it87\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon22/fan1_input", "700\n");
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);

    g_assert_cmpuint(snap->fans->len, ==, 7);
    g_assert_cmpstr(fan_at(snap->fans, 0)->label, ==, "nct6687@hwmon3 fan1");
    g_assert_cmpstr(fan_at(snap->fans, 0)->id, ==, "nct6687@hwmon3/fan1");
    g_assert_cmpstr(fan_at(snap->fans, 3)->id, ==, "nct6687@hwmon3/fan7");
    g_assert_cmpstr(fan_at(snap->fans, 4)->id, ==, "hwmon11/fan1");
    g_assert_cmpstr(fan_at(snap->fans, 5)->label, ==, "nct6687@nct6687.2592 fan1");
    g_assert_cmpstr(fan_at(snap->fans, 5)->id, ==, "nct6687@nct6687.2592/fan1");
    g_assert_cmpstr(fan_at(snap->fans, 6)->id, ==, "it87/fan1");
    GHashTable *ids = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint i = 0; i < snap->fans->len; i++) {
        g_hash_table_add(ids, fan_at(snap->fans, i)->id);
    }
    g_assert_cmpuint(g_hash_table_size(ids), ==, snap->fans->len); // all different
    g_hash_table_unref(ids);

    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

static void test_cpu_load_between_two_reads(void) {
    char *root = pcmon_fixture_make();
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *first = pcmon_sensors_collect(sensors);
    pcmon_snapshot_free(first);
    // 1000 -> 2000 jiffies in total, 850 -> 1350 of them idle: 50% busy.
    pcmon_fixture_write(root, "proc/stat", "cpu  400 0 250 1300 50 0 0 0 0 0\n");
    PcmonSnapshot *second = pcmon_sensors_collect(sensors);
    g_assert_true(second->cpu.load.set);
    g_assert_cmpfloat_with_epsilon(second->cpu.load.value, 50.0, 1e-9);
    pcmon_snapshot_free(second);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

static void test_an_empty_machine_gives_an_empty_snapshot(void) {
    char *root = g_dir_make_tmp("pcmon-empty-XXXXXX", NULL);
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);
    g_assert_cmpstr(snap->cpu.name, ==, "");
    g_assert_false(snap->cpu.has_temp);
    g_assert_false(snap->cpu.load.set);
    g_assert_cmpuint(snap->gpus->len, ==, 0);
    g_assert_cmpuint(snap->fans->len, ==, 0);
    g_assert_false(snap->ram.present);
    char *json = pcmon_snapshot_to_json(snap);
    g_assert_nonnull(strstr(json, "\"temp\": null"));
    g_assert_nonnull(strstr(json, "\"gpus\": []"));
    g_assert_nonnull(strstr(json, "\"ram\": null"));
    g_free(json);
    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

static void test_json_numbers_and_strings(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "proc/cpuinfo", "model name\t: A \"quoted\" \\ CPU\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon1/temp1_input", "33500\n");
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);
    char *json = pcmon_snapshot_to_json(snap);
    g_assert_nonnull(strstr(json, "\"name\": \"A \\\"quoted\\\" \\\\ CPU\""));
    g_assert_nonnull(strstr(json, "\"value\": 33.5"));
    g_assert_nonnull(strstr(json, "\"vram_total\": 27632381952"));
    g_assert_nonnull(strstr(json, "\"shared_memory\": true"));
    // Each fan's id comes right after its label.
    g_assert_nonnull(strstr(json, "\"label\": \"nct6687 fan1\",\n      \"id\": \"nct6687/fan1\",\n"
                                  "      \"value\": 858,"));
    g_assert_nonnull(strstr(json, "\"label\": \"fan1\",\n          \"id\": \"fan1\",\n"));
    g_free(json);
    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    pcmon_fixture_remove(root);
}

// Text from drivers is not always UTF-8, and JSON has no NaN; the output must still be JSON.
static void test_json_stays_valid_with_odd_input(void) {
    PcmonSnapshot *snap = pcmon_snapshot_new();
    snap->cpu.name = g_strdup("Bad \xff\xfe name");
    g_ptr_array_add(snap->fans, pcmon_fan_new("caf\xc3 fan1", 33.5, FALSE)); // cut-off sequence
    snap->ram.present = TRUE;
    snap->ram.used = NAN;
    snap->ram.total = INFINITY;
    char *json = pcmon_snapshot_to_json(snap);
    g_assert_true(g_utf8_validate(json, -1, NULL));
    g_assert_nonnull(strstr(json, "\"name\": \"Bad \xef\xbf\xbd")); // U+FFFD
    g_assert_nonnull(strstr(json, "\"label\": \"caf\xef\xbf\xbd fan1\""));
    g_assert_nonnull(strstr(json, "\"id\": null")); // made by pcmon_fan_new, as NVIDIA fans are
    g_assert_nonnull(strstr(json, "\"used\": null"));
    g_assert_nonnull(strstr(json, "\"total\": null"));
    g_free(json);
    pcmon_snapshot_free(snap);
}

// Numbers use '.' even where the C library would write "33,5".
static void test_json_numbers_ignore_the_locale(void) {
    static const char *const kCommaLocales[] = {"de_DE.UTF-8", "de_DE.utf8",  "fr_FR.UTF-8",
                                                "fr_FR.utf8",  "ru_RU.UTF-8", "ru_RU.utf8"};
    char *saved = g_strdup(setlocale(LC_NUMERIC, NULL));
    gboolean found = FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(kCommaLocales) && !found; i++) {
        found = setlocale(LC_NUMERIC, kCommaLocales[i]) != NULL;
    }
    if (!found) {
        g_free(saved);
        g_test_skip("no locale with a decimal comma is installed");
        return;
    }
    g_assert_cmpstr(localeconv()->decimal_point, ==, ",");
    PcmonSnapshot *snap = pcmon_snapshot_new();
    g_ptr_array_add(snap->fans, pcmon_fan_new("fan1", 33.5, TRUE));
    snap->ram.present = TRUE;
    snap->ram.used = 0.1;
    snap->ram.total = 27632381952.0;
    char *json = pcmon_snapshot_to_json(snap);
    setlocale(LC_NUMERIC, saved);
    g_assert_nonnull(strstr(json, "\"value\": 33.5,"));
    g_assert_nonnull(strstr(json, "\"used\": 0.1,"));
    g_assert_nonnull(strstr(json, "\"total\": 27632381952\n"));
    g_free(json);
    pcmon_snapshot_free(snap);
    g_free(saved);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/sensors/snapshot_of_the_fixture_machine",
                    test_snapshot_of_the_fixture_machine);
    g_test_add_func("/sensors/cpu_load_between_two_reads", test_cpu_load_between_two_reads);
    g_test_add_func("/sensors/empty_machine", test_an_empty_machine_gives_an_empty_snapshot);
    g_test_add_func("/sensors/json_numbers_and_strings", test_json_numbers_and_strings);
    g_test_add_func("/sensors/shared_chip_names",
                    test_chips_sharing_a_name_get_their_device_in_the_id);
    g_test_add_func("/sensors/json_odd_input", test_json_stays_valid_with_odd_input);
    g_test_add_func("/sensors/json_locale", test_json_numbers_ignore_the_locale);
    return g_test_run();
}
