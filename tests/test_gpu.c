// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for GPU discovery, lspci name cleaning and nvidia-smi parsing.

#include <glib.h>

#include "core/gpu.h"
#include "core/nvidia.h"
#include "fixture.h"

static void check_name(const char *line, const char *vendor, const char *expected) {
    char *name = pcmon_pretty_gpu_name(line, vendor);
    g_assert_cmpstr(name, ==, expected);
    g_free(name);
}

// Expected values come from running the Python original on the same lines.
static void test_pretty_gpu_name(void) {
    check_name("03:00.0 \"VGA compatible controller\" \"Advanced Micro Devices, Inc. [AMD/ATI]\" "
               "\"Navi 31 [Radeon RX 7900 XTX]\" -rc8 -p00 \"XFX\" \"Speedster\"",
               "AMD", "AMD Radeon RX 7900 XTX");
    check_name("00:02.0 \"VGA compatible controller\" \"Intel Corporation\" "
               "\"AlderLake-S GT1 [UHD Graphics 770]\" -r0c",
               "Intel", "Intel UHD Graphics 770");
    check_name("01:00.0 \"VGA\" \"NVIDIA Corporation\" \"GA104 [GeForce RTX 3070]\" -ra1", "NVIDIA",
               "NVIDIA GeForce RTX 3070");
    check_name("01:00.0 \"VGA\" \"Vendor\" \"Plain Name\" -ra1", "GPU", "Plain Name");
    check_name("01:00.0 \"VGA\" \"Vendor\"", "AMD", NULL);
    check_name("", "AMD", NULL);
    check_name("a \"unterminated", "AMD", NULL);
    check_name(NULL, "AMD", NULL);
}

static void test_parse_nvidia_smi(void) {
    GHashTable *t =
        pcmon_parse_nvidia_smi("00000000:01:00.0, NVIDIA GeForce RTX 3070, 54, 1024, 8192, 35, 12\n"
                               "00000000:02:00.0, Tesla T4, [N/A], 0, 15360, [N/A]\n");
    g_assert_cmpuint(g_hash_table_size(t), ==, 2);
    const PcmonNvidiaGpu *a = g_hash_table_lookup(t, "0000:01:00.0");
    g_assert_nonnull(a);
    g_assert_cmpstr(a->name, ==, "NVIDIA GeForce RTX 3070");
    g_assert_true(a->temp.set);
    g_assert_cmpfloat(a->temp.value, ==, 54.0);
    g_assert_cmpfloat(a->used.value, ==, 1073741824.0);
    g_assert_cmpfloat(a->total.value, ==, 8589934592.0);
    g_assert_cmpfloat(a->fan_pct.value, ==, 35.0);
    g_assert_cmpfloat(a->load.value, ==, 12.0);
    const PcmonNvidiaGpu *b = g_hash_table_lookup(t, "0000:02:00.0");
    g_assert_nonnull(b);
    g_assert_false(b->temp.set);
    g_assert_false(b->fan_pct.set);
    g_assert_false(b->load.set); // no seventh column
    g_assert_cmpfloat(b->total.value, ==, 16106127360.0);
    g_hash_table_unref(t);

    t = pcmon_parse_nvidia_smi("garbage\n");
    g_assert_cmpuint(g_hash_table_size(t), ==, 0);
    g_hash_table_unref(t);
    t = pcmon_parse_nvidia_smi(NULL);
    g_assert_cmpuint(g_hash_table_size(t), ==, 0);
    g_hash_table_unref(t);
}

static void test_reader_finds_both_gpus(void) {
    char *root = pcmon_fixture_make();
    char *sys = g_build_filename(root, "sys", NULL);
    PcmonGpuReader *reader = pcmon_gpu_reader_new(sys, FALSE);
    GHashTable *devs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, devs);
    // card2-DP-1 is a connector and is skipped; card1 comes before card2.
    g_assert_cmpuint(gpus->len, ==, 2);
    g_assert_cmpuint(g_hash_table_size(devs), ==, 2);

    const PcmonGpu *intel = g_ptr_array_index(gpus, 0);
    g_assert_cmpstr(intel->name, ==, "Intel GPU (card1)");
    g_assert_cmpstr(intel->vendor, ==, "Intel");
    g_assert_cmpstr(intel->slot, ==, "0000:00:02.0");
    g_assert_true(intel->shared_memory);
    g_assert_false(intel->load.set);
    g_assert_cmpuint(intel->temps->len, ==, 0);

    const PcmonGpu *amd = g_ptr_array_index(gpus, 1);
    g_assert_cmpstr(amd->name, ==, "AMD Radeon RX 7900 XTX");
    g_assert_cmpstr(amd->slot, ==, "0000:03:00.0");
    g_assert_false(amd->shared_memory);
    g_assert_cmpfloat(amd->load.value, ==, 6.0);
    g_assert_cmpfloat(amd->vram_total.value, ==, 27632381952.0);
    g_assert_cmpuint(amd->temps->len, ==, 3);
    g_assert_cmpstr(((const PcmonTemp *)g_ptr_array_index(amd->temps, 1))->label, ==, "junction");
    g_assert_cmpuint(amd->fans->len, ==, 1);
    g_assert_cmpfloat(((const PcmonFan *)g_ptr_array_index(amd->fans, 0))->value, ==, 621.0);

    g_ptr_array_unref(gpus);
    g_hash_table_unref(devs);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

static void test_card_without_vendor_is_skipped(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "sys/class/drm/card7/device/uevent", "PCI_SLOT_NAME=0000:09:00.0\n");
    char *sys = g_build_filename(root, "sys", NULL);
    PcmonGpuReader *reader = pcmon_gpu_reader_new(sys, FALSE);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(gpus->len, ==, 2);
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

static void test_unknown_vendor_and_name_fallback(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "sys/class/drm/card5/device/vendor", "0x1234\n");
    char *sys = g_build_filename(root, "sys", NULL);
    PcmonGpuReader *reader = pcmon_gpu_reader_new(sys, FALSE);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(gpus->len, ==, 3);
    const PcmonGpu *odd = g_ptr_array_index(gpus, 2);
    g_assert_cmpstr(odd->vendor, ==, "GPU");
    g_assert_cmpstr(odd->name, ==, "GPU GPU (card5)");
    g_assert_null(odd->slot);
    g_assert_false(odd->shared_memory);
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

// Stands in for nvidia-smi and counts how often the reader asks it.
typedef struct {
    guint calls;
    const char *output;
} FakeSmi;

static char *fake_smi(gpointer data) {
    FakeSmi *smi = data;
    smi->calls++;
    return g_strdup(smi->output);
}

#define SMI_3070 "00000000:01:00.0, NVIDIA GeForce RTX 3070, 54, 1024, 8192, 35, 12\n"

// The fixture has Intel and AMD cards only: nvidia-smi is not asked, even when it would answer.
static void test_smi_not_asked_without_nvidia_card(void) {
    char *root = pcmon_fixture_make();
    char *sys = g_build_filename(root, "sys", NULL);
    FakeSmi smi = {0, SMI_3070};
    PcmonGpuReader *reader = pcmon_gpu_reader_new_with_smi(sys, fake_smi, &smi);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(gpus->len, ==, 2);
    g_assert_cmpuint(smi.calls, ==, 0);
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

static void test_smi_asked_for_nvidia_card(void) {
    char *root = pcmon_fixture_make();
    pcmon_fixture_write(root, "sys/class/drm/card0/device/vendor", "0x10de\n");
    pcmon_fixture_write(root, "sys/class/drm/card0/device/uevent", "PCI_SLOT_NAME=0000:01:00.0\n");
    char *sys = g_build_filename(root, "sys", NULL);
    FakeSmi smi = {0, SMI_3070};
    PcmonGpuReader *reader = pcmon_gpu_reader_new_with_smi(sys, fake_smi, &smi);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(smi.calls, ==, 1);
    g_assert_cmpuint(gpus->len, ==, 3);
    const PcmonGpu *nv = g_ptr_array_index(gpus, 0);
    g_assert_cmpstr(nv->vendor, ==, "NVIDIA");
    g_assert_cmpstr(nv->name, ==, "NVIDIA GeForce RTX 3070");
    g_assert_false(nv->shared_memory);
    g_assert_cmpuint(nv->temps->len, ==, 1);
    g_assert_cmpfloat(((const PcmonTemp *)g_ptr_array_index(nv->temps, 0))->value, ==, 54.0);
    g_assert_cmpfloat(nv->vram_total.value, ==, 8589934592.0);
    g_assert_cmpfloat(nv->load.value, ==, 12.0);
    g_assert_cmpuint(nv->fans->len, ==, 1);
    g_assert_true(((const PcmonFan *)g_ptr_array_index(nv->fans, 0))->percent);
    const PcmonGpu *amd = g_ptr_array_index(gpus, 2); // not in the nvidia-smi answer: unchanged
    g_assert_cmpstr(amd->name, ==, "AMD Radeon RX 7900 XTX");
    g_assert_cmpuint(amd->temps->len, ==, 3);
    g_ptr_array_unref(gpus);
    gpus = pcmon_gpu_reader_read(reader, NULL); // within two seconds: the cached answer is used
    g_assert_cmpuint(smi.calls, ==, 1);
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

// Only an Intel GPU at 0000:00:02.x is integrated. i915 and xe give a discrete card (Arc) no
// VRAM size either, so it must not be taken for one that shares system RAM.
static void test_intel_shared_memory_by_slot(void) {
    static const struct {
        const char *slot; // NULL: no PCI_SLOT_NAME
        gboolean shared;
    } cases[] = {
        {"0000:03:00.0", FALSE}, // a discrete card (Arc)
        {"0000:00:02.0", TRUE},  // the integrated GPU
        {"0000:00:02.1", TRUE},  // a virtual function of it (SR-IOV)
        {"0001:00:02.0", FALSE}, // another PCI domain
        {"0000:01:02.0", FALSE}, // another bus
        {NULL, FALSE},
    };
    char *root = g_dir_make_tmp("pcmon-gpu-XXXXXX", NULL);
    g_assert_nonnull(root);
    for (guint i = 0; i < G_N_ELEMENTS(cases); i++) {
        char *dir = g_strdup_printf("sys/class/drm/card%u/device", i);
        char *vendor = g_strconcat(dir, "/vendor", NULL);
        pcmon_fixture_write(root, vendor, "0x8086\n");
        if (cases[i].slot != NULL) {
            char *uevent = g_strconcat(dir, "/uevent", NULL);
            char *text = g_strdup_printf("DRIVER=i915\nPCI_SLOT_NAME=%s\n", cases[i].slot);
            pcmon_fixture_write(root, uevent, text);
            g_free(uevent);
            g_free(text);
        }
        g_free(vendor);
        g_free(dir);
    }
    char *sys = g_build_filename(root, "sys", NULL);
    PcmonGpuReader *reader = pcmon_gpu_reader_new(sys, FALSE);
    GPtrArray *gpus = pcmon_gpu_reader_read(reader, NULL);
    g_assert_cmpuint(gpus->len, ==, G_N_ELEMENTS(cases));
    for (guint i = 0; i < gpus->len; i++) {
        const PcmonGpu *gpu = g_ptr_array_index(gpus, i);
        g_assert_cmpstr(gpu->slot, ==, cases[i].slot);
        g_assert_cmpint(gpu->shared_memory, ==, cases[i].shared);
    }
    g_ptr_array_unref(gpus);
    pcmon_gpu_reader_free(reader);
    g_free(sys);
    pcmon_fixture_remove(root);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/gpu/pretty_gpu_name", test_pretty_gpu_name);
    g_test_add_func("/gpu/parse_nvidia_smi", test_parse_nvidia_smi);
    g_test_add_func("/gpu/reader_finds_both_gpus", test_reader_finds_both_gpus);
    g_test_add_func("/gpu/card_without_vendor_is_skipped", test_card_without_vendor_is_skipped);
    g_test_add_func("/gpu/unknown_vendor_and_name_fallback", test_unknown_vendor_and_name_fallback);
    g_test_add_func("/gpu/smi_not_asked_without_nvidia_card",
                    test_smi_not_asked_without_nvidia_card);
    g_test_add_func("/gpu/smi_asked_for_nvidia_card", test_smi_asked_for_nvidia_card);
    g_test_add_func("/gpu/intel_shared_memory_by_slot", test_intel_shared_memory_by_slot);
    return g_test_run();
}
