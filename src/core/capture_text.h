// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The capture text format (described in capture.h): its records, written out and read back.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef enum {
    PCMON_REC_COMMENT,    // path: the comment text (written, never read back)
    PCMON_REC_FILE,       // path; data: the content
    PCMON_REC_UNREADABLE, // path; data: the reason
    PCMON_REC_LINK,       // path; data: the target
    PCMON_REC_DIR,        // path
    PCMON_REC_EXTRA,      // path: the name; data: the content
} PcmonRecordKind;

typedef struct {
    PcmonRecordKind kind;
    char *path;
    GString *data; // may hold NUL bytes
} PcmonRecord;

// data may be NULL (empty); len -1 means data is NUL-terminated.
PcmonRecord *pcmon_record_new(PcmonRecordKind kind, const char *path, const char *data, gssize len);
GPtrArray *pcmon_record_array_new(void);

// The whole capture text: the "pcmon-capture 1" line, then the records in order.
GString *pcmon_capture_text_build(const GPtrArray *records);

// The records of a capture text, comments left out. NULL with error set
// (PCMON_CAPTURE_ERROR_FORMAT, naming the line) when the text is not a valid capture.
GPtrArray *pcmon_capture_text_parse(const char *text, gsize len, GError **error);

// Whether target is relative, zero or more ".." then names, and stays inside the tree when read
// from the folder that holds the link at path.
gboolean pcmon_capture_target_ok(const char *path, const char *target);

G_END_DECLS
