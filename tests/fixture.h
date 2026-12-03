// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds a fake /sys and /proc tree that looks like the author's PC, for the tests.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

// Writes the tree under root (which must exist). Returns FALSE when a file cannot be written.
gboolean pcmon_fixture_build(const char *root);

// A new temporary directory holding the tree; the caller removes it with pcmon_fixture_remove.
char *pcmon_fixture_make(void);
void pcmon_fixture_remove(char *root);

// Writes one file under root, creating the folders; used by tests that need a variant tree.
gboolean pcmon_fixture_write(const char *root, const char *relative, const char *content);
gboolean pcmon_fixture_link(const char *root, const char *relative, const char *target);

// A new temporary directory holding the tree of a capture file (see core/capture.h); NULL, with
// the reason printed, when it cannot be loaded. The caller removes it with pcmon_fixture_remove.
char *pcmon_fixture_load(const char *capture_file);

// The same for a capture in tests/machines/ (PCMON_TEST_MACHINES), such as "ryzen-desktop.txt".
char *pcmon_fixture_load_machine(const char *name);

G_END_DECLS
