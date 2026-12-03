// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The capture text format (described in capture.h): its records, written out and read back.

#pragma once

#include <glib.h>

typedef enum {
    PC_REC_COMMENT,    // path: the comment text (written, never read back)
    PC_REC_FILE,       // path; data: the content
    PC_REC_UNREADABLE, // path; data: the reason
    PC_REC_LINK,       // path; data: the target
    PC_REC_DIR,        // path
    PC_REC_EXTRA,      // path: the name; data: the content
} PcRecordKind;

typedef struct {
    PcRecordKind kind;
    char *path;
    GString *data; // may hold NUL bytes
} PcRecord;

// data may be NULL (empty); len -1 means data is NUL-terminated.
PcRecord *pc_record_new(PcRecordKind kind, const char *path, const char *data, gssize len);
GPtrArray *pc_record_array_new(void);

// The whole capture text: the "pcmon-capture 1" line, then the records in order.
GString *pc_capture_text_build(const GPtrArray *records);

// The records of a capture text, comments left out. NULL with error set (PC_CAPTURE_ERROR_FORMAT,
// naming the line) when the text is not a valid capture.
GPtrArray *pc_capture_text_parse(const char *text, gsize len, GError **error);

// Whether target is relative, zero or more ".." then names, and stays inside the tree when read
// from the folder that holds the link at path.
gboolean pc_capture_target_ok(const char *path, const char *target);
