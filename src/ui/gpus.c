// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Draws each GPU's load, temperatures, VRAM and fans into its own section.

#include "ui/gpus.h"

#include "core/format.h"
#include "ui/label.h"
#include "ui/section.h"

#define GIB (1024.0 * 1024.0 * 1024.0)

struct PcGpus {
    const PcSettings *settings;
    GtkWidget *gpu_box;
    GtkWidget *no_gpu;
    GHashTable *gpu_sections; // key -> PcSection*
};

// What a GPU's section is kept under from one snapshot to the next: its PCI slot, or its
// position in the snapshot when it has none.
static char *gpu_key(const PcGpu *gpu, guint index) {
    return gpu->slot != NULL ? g_strdup(gpu->slot) : g_strdup_printf("%u", index);
}

static PcSection *gpu_section(PcGpus *g, const PcGpu *gpu, const char *key) {
    PcSection *sec = g_hash_table_lookup(g->gpu_sections, key);
    if (sec == NULL) {
        sec =
            pc_section_new(GTK_BOX(g->gpu_box), gpu->name, "No sensor data exposed by the driver");
        g_hash_table_insert(g->gpu_sections, g_strdup(key), sec);
    }
    return sec;
}

static void render_gpu(PcGpus *g, const PcGpu *gpu, const char *key) {
    PcSection *sec = gpu_section(g, gpu, key);
    gtk_label_set_text(GTK_LABEL(sec->title), gpu->name);
    gtk_widget_set_tooltip_text(sec->title, gpu->name);
    pc_section_begin(sec);
    if (gpu->load.set) {
        char *text = g_strdup_printf("%.0f%%", gpu->load.value);
        pc_row_update(pc_section_row(sec, "load", "Load"), text, gpu->load.value / 100,
                      PC_USAGE_WARN, PC_USAGE_CRIT);
        g_free(text);
    }
    for (guint i = 0; i < gpu->temps->len; i++) {
        const PcTemp *t = g_ptr_array_index(gpu->temps, i);
        char *key = g_strconcat("t:", t->label, NULL);
        char *name = pc_temp_name(t->label);
        char *text = g_strdup_printf("%.0f °C", t->value);
        pc_row_update(pc_section_row(sec, key, name), text, pc_temp_frac(t), PC_TEMP_WARN,
                      PC_TEMP_CRIT);
        g_free(key);
        g_free(name);
        g_free(text);
    }
    if (gpu->vram_total.set && gpu->vram_total.value != 0) {
        double used = gpu->vram_used.set ? gpu->vram_used.value : 0;
        char *text = g_strdup_printf("%.1f / %.1f GiB", used / GIB, gpu->vram_total.value / GIB);
        pc_row_update(pc_section_row(sec, "vram", "VRAM"), text, used / gpu->vram_total.value,
                      PC_USAGE_WARN, PC_USAGE_CRIT);
        g_free(text);
    } else if (gpu->shared_memory && g->settings->show_shared_memory) {
        pc_row_update(pc_section_row(sec, "vram", "VRAM"), "shared with system RAM", -1, 0, 0);
    }
    for (guint i = 0; i < gpu->fans->len; i++) {
        const PcFan *f = g_ptr_array_index(gpu->fans, i);
        char *key = g_strconcat("f:", f->label, NULL);
        char *name = pc_fan_name(f, gpu->fans->len);
        char *text = pc_format_fan(f);
        pc_row_update(pc_section_row(sec, key, name), text, -1, 0, 0);
        g_free(key);
        g_free(name);
        g_free(text);
    }
    pc_section_finish(sec);
    // An integrated GPU with nothing to show (line turned off) is hidden entirely.
    gtk_widget_set_visible(sec->container, pc_section_has_rows(sec) || !gpu->shared_memory);
}

// Hides the sections of GPUs that are not in the snapshot any more (drawn holds the keys of
// those that are). render_gpu shows a section again when its GPU comes back.
static void hide_gone_gpus(PcGpus *g, GHashTable *drawn) {
    GHashTableIter iter;
    gpointer key;
    gpointer sec;
    g_hash_table_iter_init(&iter, g->gpu_sections);
    while (g_hash_table_iter_next(&iter, &key, &sec)) {
        if (!g_hash_table_contains(drawn, key)) {
            gtk_widget_set_visible(((PcSection *)sec)->container, FALSE);
        }
    }
}

void pc_gpus_update(PcGpus *gpus, const GPtrArray *list) {
    gtk_widget_set_visible(gpus->no_gpu, list->len == 0);
    GHashTable *drawn = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < list->len; i++) {
        const PcGpu *gpu = g_ptr_array_index((GPtrArray *)list, i);
        char *key = gpu_key(gpu, i);
        render_gpu(gpus, gpu, key);
        g_hash_table_add(drawn, key);
    }
    hide_gone_gpus(gpus, drawn);
    g_hash_table_unref(drawn);
}

PcGpus *pc_gpus_new(GtkBox *parent, const PcSettings *settings) {
    PcGpus *g = g_new0(PcGpus, 1);
    g->settings = settings;
    g->gpu_sections =
        g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)pc_section_free);
    g->gpu_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_box_append(parent, g->gpu_box);
    g->no_gpu = pc_label_new("No GPU found", "dim", FALSE, FALSE);
    gtk_widget_set_visible(g->no_gpu, FALSE);
    gtk_box_append(parent, g->no_gpu);
    return g;
}

void pc_gpus_free(PcGpus *gpus) {
    if (gpus == NULL) {
        return;
    }
    g_hash_table_unref(gpus->gpu_sections);
    g_free(gpus);
}
