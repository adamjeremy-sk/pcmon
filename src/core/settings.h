// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The saved options (settings.ini): window behaviour, display switches and fan names.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

#define PCMON_MIN_OPACITY 30 // percent; lower than this and the window is effectively invisible

typedef enum {
    PCMON_THEME_SYSTEM, // leave the desktop theme alone
    PCMON_THEME_LIGHT,
    PCMON_THEME_DARK,
} PcmonTheme;

typedef struct {
    gboolean always_on_top;
    int opacity; // PCMON_MIN_OPACITY..100
    gboolean show_shared_memory;
    PcmonTheme theme;
    GHashTable *fan_names; // fan id ("nct6687/fan1", see pcmon_fan_id) -> name; both g_free'd
} PcmonSettings;

// Defaults: not on top, opaque, shared-memory line shown, System theme, no fan names.
PcmonSettings *pcmon_settings_default(void);
void pcmon_settings_free(PcmonSettings *settings);

// Loads path. A missing file quietly gives the defaults. A file that exists but cannot be read
// or parsed also gives the defaults, after one line on stderr and a copy of its bytes in
// "<path>.bad" (replacing an older one), so the next save does not lose it. Never returns NULL.
PcmonSettings *pcmon_settings_load(const char *path);

// Writes the settings; errors are ignored (not being able to remember is not worth a message).
void pcmon_settings_save(const PcmonSettings *settings, const char *path);

// ~/.config/pcmon/settings.ini (honours XDG_CONFIG_HOME).
char *pcmon_settings_default_path(void);

// Replaces or removes (empty name) the name of one fan.
void pcmon_settings_set_fan_name(PcmonSettings *settings, const char *fan_id, const char *name);

G_END_DECLS
