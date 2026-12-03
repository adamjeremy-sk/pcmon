// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests on other machine shapes, loaded from the capture files in tests/machines/.

#include <glib.h>

#include "core/gpu.h"
#include "core/sensors.h"
#include "fixture.h"

typedef struct {
    char *root;
    PcmonSensors *sensors;
    PcmonSnapshot *snap;
} Machine;

static Machine load(const char *name) {
    Machine m = {pcmon_fixture_load_machine(name), NULL, NULL};
    g_assert_nonnull(m.root);
    m.sensors = pcmon_sensors_new(m.root);
    m.snap = pcmon_sensors_collect(m.sensors);
    return m;
}

static void unload(Machine *m) {
    pcmon_snapshot_free(m->snap);
    pcmon_sensors_free(m->sensors);
    pcmon_fixture_remove(m->root);
}

static const PcmonFan *fan_at(const GPtrArray *fans, guint index) {
    return g_ptr_array_index((GPtrArray *)fans, index);
}

static const PcmonGpu *gpu_at(const PcmonSnapshot *snap, guint index) {
    return g_ptr_array_index(snap->gpus, index);
}

// The system fans are exactly ids, in this order.
static void assert_fan_ids(const PcmonSnapshot *snap, const char *const *ids, guint count) {
    for (guint i = 0; i < snap->fans->len && i < count; i++) {
        g_assert_cmpstr(fan_at(snap->fans, i)->id, ==, ids[i]);
    }
    g_assert_cmpuint(snap->fans->len, ==, count);
}

static void assert_cpu_temp(const PcmonSnapshot *snap, const char *label, double value) {
    g_assert_true(snap->cpu.has_temp);
    g_assert_cmpstr(snap->cpu.temp.label, ==, label);
    g_assert_cmpfloat(snap->cpu.temp.value, ==, value);
}

// k10temp's Tctl is the CPU temperature; the AMD card's fan stays with the card.
static void test_ryzen_desktop(void) {
    static const char *const kFans[] = {"nct6775/fan1", "nct6775/fan2", "nct6775/fan3",
                                        "nct6775/fan4", "nct6775/fan5"};
    Machine m = load("ryzen-desktop.txt");
    g_assert_cmpstr(m.snap->cpu.name, ==, "AMD Ryzen 7 5800X 8-Core Processor");
    assert_cpu_temp(m.snap, "Tctl", 48.875);
    g_assert_false(m.snap->cpu.temp.crit.set); // k10temp gives none

    g_assert_cmpuint(m.snap->gpus->len, ==, 1);
    const PcmonGpu *gpu = gpu_at(m.snap, 0);
    g_assert_cmpstr(gpu->vendor, ==, "AMD");
    g_assert_cmpstr(gpu->slot, ==, "0000:0c:00.0");
    g_assert_cmpstr(gpu->name, ==, "AMD GPU (card1)"); // no product_name, no lspci for a tree
    g_assert_false(gpu->shared_memory);
    g_assert_cmpfloat(gpu->vram_total.value, ==, 17163091968.0);
    g_assert_cmpfloat(gpu->load.value, ==, 3.0);
    g_assert_cmpuint(gpu->temps->len, ==, 3);
    g_assert_cmpstr(((const PcmonTemp *)g_ptr_array_index(gpu->temps, 1))->label, ==, "junction");
    g_assert_cmpuint(gpu->fans->len, ==, 1);
    g_assert_cmpstr(fan_at(gpu->fans, 0)->id, ==, "fan1");

    assert_fan_ids(m.snap, kFans, G_N_ELEMENTS(kFans)); // no amdgpu fan among them
    g_assert_cmpstr(fan_at(m.snap->fans, 0)->label, ==, "nct6775 fan1");
    g_assert_cmpfloat(fan_at(m.snap->fans, 1)->value, ==, 0.0);
    g_assert_cmpfloat(fan_at(m.snap->fans, 3)->value, ==, 0.0);
    g_assert_true(m.snap->ram.present);
    g_assert_cmpfloat(m.snap->ram.total, ==, 32788828.0 * 1024);
    unload(&m);
}

// Labelled fans keep their fanN ids; the integrated GPU shares system RAM.
static void test_laptop_labelled_fans(void) {
    static const char *const kFans[] = {"dell_smm/fan1", "dell_smm/fan2"};
    Machine m = load("laptop-labelled-fans.txt");
    g_assert_cmpstr(m.snap->cpu.name, ==, "11th Gen Intel(R) Core(TM) i7-11800H @ 2.30GHz");
    assert_cpu_temp(m.snap, "Package id 0", 54.0);
    g_assert_cmpfloat(m.snap->cpu.temp.crit.value, ==, 100.0);

    g_assert_cmpuint(m.snap->gpus->len, ==, 1);
    const PcmonGpu *gpu = gpu_at(m.snap, 0);
    g_assert_cmpstr(gpu->vendor, ==, "Intel");
    g_assert_cmpstr(gpu->slot, ==, "0000:00:02.0");
    g_assert_true(gpu->shared_memory);
    g_assert_false(gpu->vram_total.set);
    g_assert_cmpuint(gpu->temps->len, ==, 0);
    g_assert_cmpuint(gpu->fans->len, ==, 0);

    assert_fan_ids(m.snap, kFans, G_N_ELEMENTS(kFans));
    g_assert_cmpstr(fan_at(m.snap->fans, 0)->label, ==, "dell_smm Processor Fan");
    g_assert_cmpstr(fan_at(m.snap->fans, 1)->label, ==, "dell_smm Video Fan");
    g_assert_cmpfloat(fan_at(m.snap->fans, 1)->value, ==, 0.0);
    g_assert_true(m.snap->ram.present);
    unload(&m);
}

// Two chips called nct6775 get their platform device in the ids, also counting the one whose
// second fan fails to read; the USB controller keeps its plain name.
static void test_two_fan_chips(void) {
    static const char *const kFans[] = {
        "nct6775@nct6775.656/fan1",  "nct6775@nct6775.656/fan2", "nct6775@nct6775.656/fan3",
        "nct6775@nct6775.2592/fan1", "nzxtsmart2/fan1",          "nzxtsmart2/fan2",
        "nzxtsmart2/fan3",
    };
    Machine m = load("two-fan-chips.txt");
    g_assert_cmpstr(m.snap->cpu.name, ==, "Intel(R) Core(TM) i7-10700KF CPU @ 3.80GHz");
    assert_cpu_temp(m.snap, "Package id 0", 41.0);

    g_assert_cmpuint(m.snap->gpus->len, ==, 1);
    const PcmonGpu *gpu = gpu_at(m.snap, 0);
    g_assert_cmpstr(gpu->vendor, ==, "NVIDIA");
    g_assert_cmpstr(gpu->slot, ==, "0000:01:00.0");
    g_assert_cmpstr(gpu->name, ==, "NVIDIA GPU (card0)"); // nvidia-smi is not asked for a tree
    g_assert_false(gpu->shared_memory);

    assert_fan_ids(m.snap, kFans, G_N_ELEMENTS(kFans));
    g_assert_cmpstr(fan_at(m.snap->fans, 3)->label, ==, "nct6775@nct6775.2592 fan1");
    g_assert_cmpfloat(fan_at(m.snap->fans, 4)->value, ==, 820.0);
    unload(&m);
}

static char *read_extra(gpointer path) {
    char *text = NULL;
    g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
    return text;
}

// The nvidia-smi and lspci output in a capture give what the real machine would have shown.
static void test_captured_helper_output(void) {
    char *root = pcmon_fixture_load_machine("two-fan-chips.txt");
    g_assert_nonnull(root);
    char *smi = g_build_filename(root, "extra", "nvidia-smi", NULL);
    char *sys = g_build_filename(root, "sys", NULL);
    PcmonGpuReader *reader = pcmon_gpu_reader_new_with_smi(sys, read_extra, smi);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(gpus->len, ==, 1);
    const PcmonGpu *gpu = g_ptr_array_index(gpus, 0);
    g_assert_cmpstr(gpu->name, ==, "NVIDIA GeForce RTX 3070");
    g_assert_cmpuint(gpu->temps->len, ==, 1);
    g_assert_cmpfloat(((const PcmonTemp *)g_ptr_array_index(gpu->temps, 0))->value, ==, 47.0);
    g_assert_cmpfloat(gpu->vram_total.value, ==, 8192.0 * 1048576.0);
    g_assert_cmpfloat(gpu->load.value, ==, 4.0);
    g_assert_cmpuint(gpu->fans->len, ==, 1);
    g_assert_true(fan_at(gpu->fans, 0)->percent);

    char *lspci = g_build_filename(root, "extra", "lspci:0000:01:00.0", NULL);
    char *line = g_strstrip(read_extra(lspci));
    char *name = pcmon_pretty_gpu_name(line, "NVIDIA");
    g_assert_cmpstr(name, ==, "NVIDIA GeForce RTX 3070");
    g_free(name);
    g_free(line);
    g_free(lspci);
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    g_free(smi);
    pcmon_fixture_remove(root);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/machines/ryzen_desktop", test_ryzen_desktop);
    g_test_add_func("/machines/laptop_labelled_fans", test_laptop_labelled_fans);
    g_test_add_func("/machines/two_fan_chips", test_two_fan_chips);
    g_test_add_func("/machines/captured_helper_output", test_captured_helper_output);
    return g_test_run();
}
