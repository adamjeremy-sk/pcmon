// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads files under a root into capture records, recording every link met on the way.

#pragma once

#include "core/capture_text.h"

typedef struct PcCapTree PcCapTree;

// A recorder for the folder root. NULL with error set when root is not a folder.
PcCapTree *pc_captree_new(const char *root, GError **error);

// Frees tree and returns its records in the order they were made, without the dir records that
// something else in the capture lies inside (loading makes those folders anyway).
GPtrArray *pc_captree_finish(PcCapTree *tree);

// Adds a record as it is: a comment or an extra block (files, links and folders come from the
// functions below). len -1 means data is NUL-terminated.
PcRecord *pc_captree_add(PcCapTree *tree, PcRecordKind kind, const char *path, const char *data,
                         gssize len);

// The real path of rel (relative to the root, possibly through links), relative to the root, or
// NULL when it does not exist, loops, or ends outside sys/ and proc/. Records each link on the
// way, and a dir record for where it leads when that is a folder.
char *pc_captree_real_path(PcCapTree *tree, const char *rel);

// Records the file at rel (which may lead through links) as a file record, or an unreadable one
// when reading it fails. Returns the record, also when it was made before; NULL when there is no
// such file.
PcRecord *pc_captree_file(PcCapTree *tree, const char *rel);
PcRecord *pc_captree_file_in(PcCapTree *tree, const char *folder, const char *name);

// Real paths (relative to the root) of the entries of the folder rel whose names match pattern,
// in pc_glob_dir's order.
GPtrArray *pc_captree_glob(PcCapTree *tree, const char *rel, const char *pattern);
