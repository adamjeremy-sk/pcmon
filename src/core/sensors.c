// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Combines the CPU, GPU, fan and RAM readers into one snapshot.

#include "core/sensors.h"

#include "core/cpu.h"
#include "core/fsread.h"
#include "core/gpu.h"
#include "core/hwmon.h"
#include "core/ram.h"

struct PcmonSensors {
    char *sys;
    char *proc;
    PcmonGpuReader *gpus;
    char *cpu_name; // read once
    gboolean have_prev;
    PcmonCpuTimes prev_cpu;
};

PcmonSensors *pcmon_sensors_new(const char *root) {
    PcmonSensors *s = g_new0(PcmonSensors, 1);
    s->sys = g_build_filename(root, "sys", NULL);
    s->proc = g_build_filename(root, "proc", NULL);
    // lspci and nvidia-smi describe the real machine, so they run only when root is "/".
    s->gpus = pcmon_gpu_reader_new(s->sys, g_strcmp0(root, "/") == 0);
    return s;
}

void pcmon_sensors_free(PcmonSensors *sensors) {
    if (sensors == NULL) {
        return;
    }
    g_free(sensors->sys);
    g_free(sensors->proc);
    g_free(sensors->cpu_name);
    pcmon_gpu_reader_free(sensors->gpus);
    g_free(sensors);
}

static gboolean read_cpu_times(const PcmonSensors *s, PcmonCpuTimes *out) {
    char *path = g_build_filename(s->proc, "stat", NULL);
    char *text = pcmon_read_text(path);
    g_free(path);
    gboolean ok = pcmon_parse_cpu_times(text, out);
    g_free(text);
    return ok;
}

// CPU busy percent since the previous call (the first call measures over 0.25 s).
static PcmonOpt cpu_load(PcmonSensors *s) {
    PcmonCpuTimes cur;
    if (!read_cpu_times(s, &cur)) {
        return pcmon_none();
    }
    PcmonCpuTimes prev = s->prev_cpu;
    if (!s->have_prev) {
        g_usleep(250 * 1000);
        prev = cur;
        PcmonCpuTimes again;
        if (read_cpu_times(s, &again)) {
            cur = again;
        }
    }
    s->prev_cpu = cur;
    s->have_prev = TRUE;
    double load;
    return pcmon_cpu_load(&prev, &cur, &load) ? pcmon_some(load) : pcmon_none();
}

// The hwmon name of dir, or the folder name when it has none.
static char *chip_name(const char *dir) {
    char *name_path = g_build_filename(dir, "name", NULL);
    char *chip = pcmon_read_text(name_path);
    g_free(name_path);
    if (chip == NULL || chip[0] == '\0') {
        g_free(chip);
        chip = g_path_get_basename(dir);
    }
    return chip;
}

// "<chip>@<device>", for a chip whose name another fan chip shares. The device (such as
// "nct6687.2592" or "0000:00:1f.3") stays the same across boots, unlike the hwmonN folder, which
// is used only when there is no device link.
static char *prefix_with_device(const char *dir, const char *chip) {
    char *link = g_build_filename(dir, "device", NULL);
    char *device;
    if (g_file_test(link, G_FILE_TEST_IS_SYMLINK) && g_file_test(link, G_FILE_TEST_EXISTS)) {
        char *real = pcmon_realpath(link);
        device = g_path_get_basename(real);
        g_free(real);
    } else {
        device = g_path_get_basename(dir);
    }
    char *prefix = g_strdup_printf("%s@%s", chip, device);
    g_free(device);
    g_free(link);
    return prefix;
}

// Whether dir has fan*_input files, readable or not, so a fan that fails to read for a moment
// does not change the ids of another chip's fans.
static gboolean has_fan_inputs(const char *dir) {
    GPtrArray *inputs = pcmon_glob_dir(dir, "fan*_input");
    gboolean any = inputs->len > 0;
    g_ptr_array_unref(inputs);
    return any;
}

// Every hwmon fan that does not belong to a GPU, including 0 RPM ones (the window decides
// what to hide). Fan ids start with the chip name, plus the device when two chips share it.
static GPtrArray *system_fans(const PcmonSensors *s, const GHashTable *gpu_devs) {
    char *hwmon_root = g_build_filename(s->sys, "class", "hwmon", NULL);
    GPtrArray *dirs = pcmon_glob_dir(hwmon_root, "hwmon*");
    g_free(hwmon_root);
    GPtrArray *chip_dirs = g_ptr_array_new();                     // borrowed from dirs
    GPtrArray *chips = g_ptr_array_new_with_free_func(g_free);    // their names, same order
    GHashTable *uses = g_hash_table_new(g_str_hash, g_str_equal); // name -> number of chips
    for (guint i = 0; i < dirs->len; i++) {
        const char *dir = g_ptr_array_index(dirs, i);
        char *device = g_build_filename(dir, "device", NULL);
        char *real = pcmon_realpath(device);
        g_free(device);
        gboolean is_gpu = g_hash_table_contains((GHashTable *)gpu_devs, real);
        g_free(real);
        if (is_gpu || !has_fan_inputs(dir)) {
            continue;
        }
        char *chip = chip_name(dir);
        g_ptr_array_add(chip_dirs, (gpointer)dir);
        g_ptr_array_add(chips, chip);
        guint count = GPOINTER_TO_UINT(g_hash_table_lookup(uses, chip));
        g_hash_table_insert(uses, chip, GUINT_TO_POINTER(count + 1));
    }
    GPtrArray *fans = pcmon_fan_array_new();
    for (guint i = 0; i < chips->len; i++) {
        const char *dir = g_ptr_array_index(chip_dirs, i);
        const char *chip = g_ptr_array_index(chips, i);
        gboolean shared = GPOINTER_TO_UINT(g_hash_table_lookup(uses, chip)) > 1;
        char *prefix = shared ? prefix_with_device(dir, chip) : g_strdup(chip);
        GPtrArray *found = pcmon_hwmon_fans(dir, prefix);
        g_free(prefix);
        for (guint k = 0; k < found->len; k++) {
            g_ptr_array_add(fans, g_steal_pointer(&g_ptr_array_index(found, k)));
        }
        g_ptr_array_unref(found);
    }
    g_hash_table_unref(uses);
    g_ptr_array_unref(chips);
    g_ptr_array_unref(chip_dirs);
    g_ptr_array_unref(dirs);
    return fans;
}

PcmonSnapshot *pcmon_sensors_collect(PcmonSensors *sensors) {
    PcmonSnapshot *snap = pcmon_snapshot_new();
    GHashTable *devs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_ptr_array_unref(snap->gpus);
    snap->gpus = pcmon_gpu_reader_read(sensors->gpus, devs);

    if (sensors->cpu_name == NULL) {
        sensors->cpu_name = pcmon_cpu_name(sensors->proc);
    }
    snap->cpu.name = g_strdup(sensors->cpu_name);
    PcmonTemp *temp = pcmon_cpu_temp(sensors->sys);
    if (temp != NULL) {
        snap->cpu.has_temp = TRUE;
        snap->cpu.temp = *temp;
        g_free(temp); // the label now belongs to the snapshot
    }
    snap->cpu.load = cpu_load(sensors);

    g_ptr_array_unref(snap->fans);
    snap->fans = system_fans(sensors, devs);
    snap->ram = pcmon_read_ram(sensors->proc);
    g_hash_table_unref(devs);
    return snap;
}
