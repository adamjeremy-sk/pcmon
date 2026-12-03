// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Allocation and release of the snapshot types.

#include "core/types.h"

PcmonTemp *pcmon_temp_new(const char *label, double value, PcmonOpt crit) {
    PcmonTemp *t = g_new0(PcmonTemp, 1);
    t->label = g_strdup(label);
    t->value = value;
    t->crit = crit;
    return t;
}

PcmonFan *pcmon_fan_new(const char *label, double value, gboolean percent) {
    PcmonFan *f = g_new0(PcmonFan, 1);
    f->label = g_strdup(label);
    f->value = value;
    f->percent = percent;
    return f;
}

void pcmon_temp_free(PcmonTemp *temp) {
    if (temp == NULL) {
        return;
    }
    g_free(temp->label);
    g_free(temp);
}

void pcmon_fan_free(PcmonFan *fan) {
    if (fan == NULL) {
        return;
    }
    g_free(fan->label);
    g_free(fan->id);
    g_free(fan);
}

GPtrArray *pcmon_temp_array_new(void) {
    return g_ptr_array_new_with_free_func((GDestroyNotify)pcmon_temp_free);
}

GPtrArray *pcmon_fan_array_new(void) {
    return g_ptr_array_new_with_free_func((GDestroyNotify)pcmon_fan_free);
}

void pcmon_gpu_free(PcmonGpu *gpu) {
    if (gpu == NULL) {
        return;
    }
    g_free(gpu->name);
    g_free(gpu->vendor);
    g_free(gpu->slot);
    if (gpu->temps != NULL) {
        g_ptr_array_unref(gpu->temps);
    }
    if (gpu->fans != NULL) {
        g_ptr_array_unref(gpu->fans);
    }
    g_free(gpu);
}

PcmonSnapshot *pcmon_snapshot_new(void) {
    PcmonSnapshot *s = g_new0(PcmonSnapshot, 1);
    s->gpus = g_ptr_array_new_with_free_func((GDestroyNotify)pcmon_gpu_free);
    s->fans = pcmon_fan_array_new();
    return s;
}

void pcmon_snapshot_free(PcmonSnapshot *snap) {
    if (snap == NULL) {
        return;
    }
    g_free(snap->cpu.name);
    if (snap->cpu.has_temp) {
        g_free(snap->cpu.temp.label);
    }
    g_ptr_array_unref(snap->gpus);
    g_ptr_array_unref(snap->fans);
    g_free(snap);
}
