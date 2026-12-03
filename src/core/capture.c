// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes a capture: records exactly the files and links that pcmon's readers look at.

#include "core/capture.h"

#include <string.h>

#include "core/capture_text.h"
#include "core/capture_tree.h"
#include "core/fsread.h"
#include "core/nvidia.h"
#include "core/proc_run.h"

#define HELPER_TIMEOUT_MS 2000 // as gpu.c and nvidia.c use

typedef struct {
    PcmonCapTree *tree;
    GPtrArray *slots; // PCI slots of the GPUs, for lspci
    gboolean nvidia;  // a GPU has NVIDIA's vendor id
} Capture;

// N of "fanN_input", as pcmon_hwmon_fans reads it; -1 when the name is not of that form.
static int fan_index(const char *name) {
    const char *digits = name + strlen("fan");
    char *end = NULL;
    gint64 n = g_ascii_strtoll(digits, &end, 10);
    return g_ascii_isdigit(digits[0]) && strcmp(end, "_input") == 0 && n <= G_MAXINT ? (int)n : -1;
}

// What pcmon_hwmon_temps, pcmon_hwmon_fans and the fan ids read in the hwmon folder at rel.
static void capture_hwmon(PcmonCapTree *t, const char *rel) {
    static const char *const kTempFiles[] = {"_label", "_crit", "_max"};
    pcmon_captree_file_in(t, rel, "name");
    GPtrArray *temps = pcmon_captree_glob(t, rel, "temp*_input");
    for (guint i = 0; i < temps->len; i++) {
        const char *input = g_ptr_array_index(temps, i);
        pcmon_captree_file(t, input);
        char *folder = g_path_get_dirname(input);
        for (gsize k = 0; k < G_N_ELEMENTS(kTempFiles); k++) {
            char *name = g_strdup_printf("temp%d%s", pcmon_tail_number(input), kTempFiles[k]);
            pcmon_captree_file_in(t, folder, name);
            g_free(name);
        }
        g_free(folder);
    }
    g_ptr_array_unref(temps);
    GPtrArray *fans = pcmon_captree_glob(t, rel, "fan*_input");
    for (guint i = 0; i < fans->len; i++) {
        const char *input = g_ptr_array_index(fans, i);
        pcmon_captree_file(t, input);
        char *base = g_path_get_basename(input);
        if (fan_index(base) >= 0) {
            char *folder = g_path_get_dirname(input);
            char *name = g_strdup_printf("fan%d_label", fan_index(base));
            pcmon_captree_file_in(t, folder, name);
            g_free(name);
            g_free(folder);
        }
        g_free(base);
    }
    g_ptr_array_unref(fans);
    char *device = g_build_filename(rel, "device", NULL);
    g_free(pcmon_captree_real_path(t, device)); // records the link
    g_free(device);
}

// "card0", "card12": a card itself, not a connector such as "card1-DP-1" (as in gpu.c).
static gboolean is_card_name(const char *name) {
    if (!g_str_has_prefix(name, "card") || name[4] == '\0') {
        return FALSE;
    }
    for (const char *p = name + 4; *p != '\0'; p++) {
        if (!g_ascii_isdigit(*p)) {
            return FALSE;
        }
    }
    return TRUE;
}

// Notes the PCI slot (from uevent) and the vendor of a GPU, for lspci and nvidia-smi.
static void note_gpu(Capture *c, const PcmonRecord *vendor, const PcmonRecord *uevent) {
    if (vendor != NULL && vendor->kind == PCMON_REC_FILE &&
        g_ascii_strncasecmp(vendor->data->str, "0x10de", 6) == 0) {
        c->nvidia = TRUE;
    }
    if (uevent == NULL || uevent->kind != PCMON_REC_FILE) {
        return;
    }
    char **lines = g_strsplit(uevent->data->str, "\n", -1);
    for (char **line = lines; *line != NULL; line++) {
        const char *slot = g_str_has_prefix(*line, "PCI_SLOT_NAME=") ? strchr(*line, '=') + 1 : "";
        // The slot becomes a program argument and part of a record name: hex digits, ':', '.'.
        if (slot[0] != '\0' && strspn(slot, "0123456789abcdefABCDEF:.") == strlen(slot)) {
            char *low = g_ascii_strdown(slot, -1);
            gboolean known = FALSE; // one lspci block per slot, or the capture would not load
            for (guint i = 0; i < c->slots->len && !known; i++) {
                known = strcmp(g_ptr_array_index(c->slots, i), low) == 0;
            }
            if (known) {
                g_free(low);
            } else {
                g_ptr_array_add(c->slots, low);
            }
            break;
        }
    }
    g_strfreev(lines);
}

// What pcmon_gpu_reader_read reads for the card at rel.
static void capture_card(Capture *c, const char *rel) {
    static const char *const kFiles[] = {"product_name", "mem_info_vram_used",
                                         "mem_info_vram_total", "gpu_busy_percent"};
    g_free(pcmon_captree_real_path(c->tree, rel)); // records the card's link
    char *dev = g_build_filename(rel, "device", NULL);
    char *real = pcmon_captree_real_path(c->tree, dev);
    if (real != NULL) {
        PcmonRecord *vendor = pcmon_captree_file_in(c->tree, real, "vendor");
        PcmonRecord *uevent = pcmon_captree_file_in(c->tree, real, "uevent");
        for (gsize i = 0; i < G_N_ELEMENTS(kFiles); i++) {
            pcmon_captree_file_in(c->tree, real, kFiles[i]);
        }
        char *hwmon = g_build_filename(real, "hwmon", NULL);
        GPtrArray *dirs = pcmon_captree_glob(c->tree, hwmon, "hwmon*");
        for (guint i = 0; i < dirs->len; i++) {
            capture_hwmon(c->tree, g_ptr_array_index(dirs, i));
        }
        g_ptr_array_unref(dirs);
        g_free(hwmon);
        note_gpu(c, vendor, uevent);
    }
    g_free(real);
    g_free(dev);
}

// Records every hwmon chip, GPU and thermal zone, in pcmon_glob_dir's order.
static void capture_sys(Capture *c, const char *root) {
    static const struct {
        const char *comment, *folder, *pattern;
    } kClasses[] = {
        {"hwmon chips", "sys/class/hwmon", "hwmon*"},
        {"GPUs (the cards, not their connectors)", "sys/class/drm", "card*"},
        {"thermal zones", "sys/class/thermal", "thermal_zone*"},
    };
    for (gsize k = 0; k < G_N_ELEMENTS(kClasses); k++) {
        pcmon_captree_add(c->tree, PCMON_REC_COMMENT, kClasses[k].comment, NULL, 0);
        char *full = g_build_filename(root, kClasses[k].folder, NULL);
        GPtrArray *found = pcmon_glob_dir(full, kClasses[k].pattern);
        for (guint i = 0; i < found->len; i++) {
            char *name = g_path_get_basename(g_ptr_array_index(found, i));
            char *rel = g_build_filename(kClasses[k].folder, name, NULL);
            if (k == 0) {
                capture_hwmon(c->tree, rel);
            } else if (k == 1 && is_card_name(name)) {
                capture_card(c, rel);
            } else if (k == 2) {
                pcmon_captree_file_in(c->tree, rel, "type");
                pcmon_captree_file_in(c->tree, rel, "temp");
            }
            g_free(rel);
            g_free(name);
        }
        g_ptr_array_unref(found);
        g_free(full);
    }
}

// Keeps only the first line of a file record that starts with prefix; empty when none does.
static void keep_line(PcmonRecord *r, const char *prefix) {
    if (r == NULL || r->kind != PCMON_REC_FILE) {
        return;
    }
    const char *start = r->data->str;
    const char *end = r->data->str + r->data->len;
    while (start < end && strncmp(start, prefix, strlen(prefix)) != 0) {
        const char *newline = memchr(start, '\n', (gsize)(end - start));
        start = newline != NULL ? newline + 1 : end;
    }
    const char *newline = start < end ? memchr(start, '\n', (gsize)(end - start)) : NULL;
    gsize keep = newline != NULL ? (gsize)(newline + 1 - start) : (gsize)(end - start);
    g_string_erase(r->data, 0, start - r->data->str);
    g_string_truncate(r->data, keep);
}

static void capture_proc(PcmonCapTree *t) {
    pcmon_captree_add(t, PCMON_REC_COMMENT,
                      "/proc: stat keeps only its \"cpu \" line, cpuinfo only its first "
                      "\"model name\" line",
                      NULL, 0);
    keep_line(pcmon_captree_file(t, "proc/stat"), "cpu ");
    keep_line(pcmon_captree_file(t, "proc/cpuinfo"), "model name");
    pcmon_captree_file(t, "proc/meminfo");
    pcmon_captree_file(t, "proc/swaps");
    pcmon_captree_file(t, "proc/sys/vm/swappiness");
}

// Runs a helper program and records what it printed as the extra block name.
static void capture_helper(PcmonCapTree *t, const char *name, const char *program, char **args) {
    char *path = g_find_program_in_path(program);
    char *out = NULL;
    if (path != NULL) {
        GPtrArray *argv = g_ptr_array_new();
        g_ptr_array_add(argv, path);
        for (char **a = args; *a != NULL; a++) {
            g_ptr_array_add(argv, *a);
        }
        g_ptr_array_add(argv, NULL);
        out = pcmon_run_capture((char *const *)argv->pdata, HELPER_TIMEOUT_MS);
        g_ptr_array_unref(argv);
    }
    char *shown = g_strjoinv(" ", args);
    char *comment = g_strdup_printf("%s %s%s", program, shown,
                                    path == NULL  ? ": not installed"
                                    : out == NULL ? ": failed or timed out"
                                                  : "");
    pcmon_captree_add(t, PCMON_REC_COMMENT, comment, NULL, 0);
    if (out != NULL) {
        pcmon_captree_add(t, PCMON_REC_EXTRA, name, out, -1);
    }
    g_free(comment);
    g_free(shown);
    g_free(out);
    g_free(path);
}

static void capture_helpers(Capture *c) {
    pcmon_captree_add(c->tree, PCMON_REC_COMMENT,
                      "helper programs (pcmon reads these only on the real machine)", NULL, 0);
    for (guint i = 0; i < c->slots->len; i++) {
        char *slot = g_ptr_array_index(c->slots, i);
        char *name = g_strconcat("lspci:", slot, NULL);
        char *args[] = {"-mm", "-s", slot, NULL};
        capture_helper(c->tree, name, "lspci", args);
        g_free(name);
    }
    if (c->nvidia) {
        char *args[] = {"--query-gpu=" PCMON_SMI_QUERY, "--format=csv,noheader,nounits", NULL};
        capture_helper(c->tree, "nvidia-smi", "nvidia-smi", args);
    }
}

gboolean pcmon_capture_write(const char *root, const char *file, GError **error) {
    Capture c = {pcmon_captree_new(root, error), NULL, FALSE};
    if (c.tree == NULL) {
        return FALSE;
    }
    c.slots = g_ptr_array_new_with_free_func(g_free);
    pcmon_captree_add(c.tree, PCMON_REC_COMMENT,
                      "The sensor files pcmon reads on one machine, made by pcmon " PCMON_VERSION
                      " (pcmon-sensors --capture).",
                      NULL, 0);
    pcmon_captree_add(c.tree, PCMON_REC_COMMENT,
                      "\"pcmon-sensors --load FILE DIR\" makes a folder of it again. "
                      "Format: src/core/capture.h.",
                      NULL, 0);
    capture_proc(c.tree);
    capture_sys(&c, root);
    // lspci and nvidia-smi describe the real machine, so they run only when root is "/".
    if (g_strcmp0(root, "/") == 0) {
        capture_helpers(&c);
    }
    GPtrArray *records = pcmon_captree_finish(c.tree);
    GString *text = pcmon_capture_text_build(records);
    gboolean ok = g_file_set_contents(file, text->str, (gssize)text->len, error);
    g_string_free(text, TRUE);
    g_ptr_array_unref(records);
    g_ptr_array_unref(c.slots);
    return ok;
}
