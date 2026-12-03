// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes capture records as text and parses them back, refusing anything that could leave the tree.

#include "core/capture_text.h"

#include <string.h>

#include "core/capture.h"

#define MAGIC "pcmon-capture"
#define FORMAT_VERSION "1"
#define NO_NEWLINE "\\ no newline at end"

GQuark pcmon_capture_error_quark(void) {
    return g_quark_from_static_string("pc-capture-error-quark");
}

static void record_free(PcmonRecord *r) {
    g_free(r->path);
    g_string_free(r->data, TRUE);
    g_free(r);
}

PcmonRecord *pcmon_record_new(PcmonRecordKind kind, const char *path, const char *data,
                              gssize len) {
    PcmonRecord *r = g_new0(PcmonRecord, 1);
    r->kind = kind;
    r->path = g_strdup(path);
    r->data = len < 0 ? g_string_new(data) : g_string_new_len(data, len);
    return r;
}

GPtrArray *pcmon_record_array_new(void) {
    return g_ptr_array_new_with_free_func((GDestroyNotify)record_free);
}

// One PATH, TARGET, REASON or NAME: bytes outside '!'..'~', and '\', become \xHH.
static void put_token(GString *out, const char *token) {
    g_string_append_c(out, ' ');
    for (const unsigned char *p = (const unsigned char *)token; *p != '\0'; p++) {
        if (*p < '!' || *p > '~' || *p == '\\') {
            g_string_append_printf(out, "\\x%02x", *p);
        } else {
            g_string_append_c(out, (char)*p);
        }
    }
}

// The content as "|" lines, and the marker when it does not end with a newline.
static void put_content(GString *out, const GString *data) {
    gsize start = 0;
    while (start < data->len) {
        const char *newline = memchr(data->str + start, '\n', data->len - start);
        gsize end = newline != NULL ? (gsize)(newline - data->str) : data->len;
        g_string_append_c(out, '|');
        g_string_append_len(out, data->str + start, (gssize)(end - start));
        g_string_append_c(out, '\n');
        if (newline == NULL) {
            g_string_append(out, NO_NEWLINE "\n");
        }
        start = end + 1;
    }
}

GString *pcmon_capture_text_build(const GPtrArray *records) {
    static const char *const kWords[] = {
        [PCMON_REC_COMMENT] = "#", [PCMON_REC_FILE] = "file", [PCMON_REC_UNREADABLE] = "unreadable",
        [PCMON_REC_LINK] = "link", [PCMON_REC_DIR] = "dir",   [PCMON_REC_EXTRA] = "extra",
    };
    GString *out = g_string_new(MAGIC " " FORMAT_VERSION "\n");
    for (guint i = 0; i < records->len; i++) {
        const PcmonRecord *r = g_ptr_array_index((GPtrArray *)records, i);
        g_string_append(out, kWords[r->kind]);
        if (r->kind == PCMON_REC_COMMENT) {
            char *text = g_strdelimit(g_strdup(r->path), "\n", ' '); // one line, always
            g_string_append_printf(out, " %s\n", text);
            g_free(text);
            continue;
        }
        put_token(out, r->path);
        if (r->kind == PCMON_REC_LINK || r->kind == PCMON_REC_UNREADABLE) {
            put_token(out, r->data->str);
        }
        g_string_append_c(out, '\n');
        if (r->kind == PCMON_REC_FILE || r->kind == PCMON_REC_EXTRA) {
            put_content(out, r->data);
        }
    }
    return out;
}

// The bytes a token stands for; NULL when it is empty, holds a raw byte outside '!'..'~', a bad
// escape or an escaped NUL.
static char *read_token(const char *token) {
    GString *out = g_string_new(NULL);
    gboolean ok = token[0] != '\0';
    for (const char *p = token; ok && *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        ok = c >= '!' && c <= '~';
        if (ok && c == '\\') {
            int high = p[1] == 'x' ? g_ascii_xdigit_value(p[2]) : -1;
            int low = high >= 0 ? g_ascii_xdigit_value(p[3]) : -1;
            ok = low >= 0 && (high != 0 || low != 0);
            if (ok) {
                c = (unsigned char)(high * 16 + low);
                p += 3;
            }
        }
        if (ok) {
            g_string_append_c(out, (char)c);
        }
    }
    if (!ok) {
        g_string_free(out, TRUE);
        return NULL;
    }
    return g_string_free(out, FALSE);
}

// A record's PATH: sys/ or proc/ and at least one more part; no empty, "." or ".." part.
static gboolean path_ok(const char *path) {
    char **parts = g_strsplit(path, "/", -1);
    gboolean ok = g_strv_length(parts) >= 2 &&
                  (strcmp(parts[0], "sys") == 0 || strcmp(parts[0], "proc") == 0);
    for (char **p = parts; ok && *p != NULL; p++) {
        ok = (*p)[0] != '\0' && strcmp(*p, ".") != 0 && strcmp(*p, "..") != 0;
    }
    g_strfreev(parts);
    return ok;
}

// An extra's NAME: one file name, printable, not "." or "..".
static gboolean name_ok(const char *name) {
    for (const char *p = name; *p != '\0'; p++) {
        if (*p < '!' || *p > '~' || *p == '/') {
            return FALSE;
        }
    }
    return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

gboolean pcmon_capture_target_ok(const char *path, const char *target) {
    guint depth = 0; // parts of the folder holding the link
    for (const char *p = path; *p != '\0'; p++) {
        depth += *p == '/';
    }
    char **parts = g_strsplit(target, "/", -1);
    guint ups = 0, names = 0;
    gboolean ok = TRUE;
    for (char **p = parts; ok && *p != NULL; p++) {
        if (strcmp(*p, "..") == 0 && names == 0) {
            ups++;
        } else {
            ok = (*p)[0] != '\0' && strcmp(*p, ".") != 0 && strcmp(*p, "..") != 0;
            names++;
        }
    }
    g_strfreev(parts);
    return ok && ups + names > 0 && ups <= depth;
}

typedef struct {
    const char *word;
    PcmonRecordKind kind;
    const char *form; // for the error message; its word count is the record's field count
} RecordForm;

static const RecordForm kForms[] = {
    {"file", PCMON_REC_FILE, "file PATH"},
    {"unreadable", PCMON_REC_UNREADABLE, "unreadable PATH REASON"},
    {"link", PCMON_REC_LINK, "link PATH TARGET"},
    {"dir", PCMON_REC_DIR, "dir PATH"},
    {"extra", PCMON_REC_EXTRA, "extra NAME"},
};

// One record line (not a comment, not content). NULL with error set when it is not valid.
static PcmonRecord *parse_record(const char *line, guint number, GError **error) {
    char **fields = g_strsplit(line, " ", -1);
    const RecordForm *form = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(kForms) && form == NULL; i++) {
        form = strcmp(fields[0], kForms[i].word) == 0 ? &kForms[i] : NULL;
    }
    char *path = NULL, *data = NULL;
    const char *problem = NULL;
    const char *shown = line; // quoted after the problem
    if (form == NULL) {
        problem = "unknown record";
    } else {
        guint count = 1;
        for (const char *p = form->form; *p != '\0'; p++) {
            count += *p == ' ';
        }
        path = g_strv_length(fields) == count ? read_token(fields[1]) : NULL;
        data = path != NULL && count == 3 ? read_token(fields[2]) : NULL;
        if (path == NULL || (count == 3 && data == NULL)) {
            problem = "expected";
            shown = form->form;
        } else if (form->kind == PCMON_REC_EXTRA ? !name_ok(path) : !path_ok(path)) {
            problem = form->kind == PCMON_REC_EXTRA ? "bad name in" : "bad path in";
        } else if (form->kind == PCMON_REC_LINK && !pcmon_capture_target_ok(path, data)) {
            problem = "bad link target in";
        }
    }
    PcmonRecord *record = NULL;
    if (problem == NULL) {
        record = pcmon_record_new(form->kind, path, data, -1);
    } else {
        g_set_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_FORMAT, "line %u: %s \"%s\"",
                    number, problem, shown);
    }
    g_free(path);
    g_free(data);
    g_strfreev(fields);
    return record;
}

// The first line: "pcmon-capture 1".
static gboolean check_magic(const char *line, gsize n, GError **error) {
    const char *expected = MAGIC " " FORMAT_VERSION;
    if (n == strlen(expected) && memcmp(line, expected, n) == 0) {
        return TRUE;
    }
    const char *why =
        "not a pcmon capture (the first line is not \"" MAGIC " " FORMAT_VERSION "\")";
    if (n == strlen(expected) + 1 && memcmp(line, expected, n - 1) == 0 && line[n - 1] == '\r') {
        why = "the file has Windows line ends (CRLF); convert it with dos2unix first";
    } else if (n > strlen(MAGIC " ") && memcmp(line, MAGIC " ", strlen(MAGIC " ")) == 0) {
        why = "a capture format this pcmon does not know (made by a newer pcmon?)";
    }
    g_set_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_FORMAT, "line 1: %s", why);
    return FALSE;
}

GPtrArray *pcmon_capture_text_parse(const char *text, gsize len, GError **error) {
    GPtrArray *records = pcmon_record_array_new();
    GHashTable *paths = g_hash_table_new(g_str_hash, g_str_equal); // borrowed from records
    PcmonRecord *open = NULL; // the file or extra that "|" lines belong to
    gboolean closed = FALSE;  // open had its "\" line: no more "|" lines
    gboolean ok = len > 0 || check_magic("", 0, error);
    guint number = 0;
    for (gsize pos = 0; ok && pos < len;) {
        const char *line = text + pos;
        const char *newline = memchr(line, '\n', len - pos);
        gsize n = newline != NULL ? (gsize)(newline - line) : len - pos;
        pos += n + 1;
        number++;
        const char *problem = NULL;
        if (number == 1) {
            ok = check_magic(line, n, error);
        } else if (n > 0 && line[0] == '|') {
            if (open == NULL || closed) {
                problem = "a \"|\" line that belongs to no file";
            } else {
                g_string_append_len(open->data, line + 1, (gssize)n - 1);
                g_string_append_c(open->data, '\n');
            }
        } else if (n > 0 && line[0] == '\\') {
            if (open == NULL || closed || open->data->len == 0) {
                problem = "a \"\\\" line that does not follow a \"|\" line";
            } else {
                g_string_truncate(open->data, open->data->len - 1);
                closed = TRUE;
            }
        } else {
            open = NULL;
            closed = FALSE;
            if (n > 0 && line[0] != '#') {
                if (memchr(line, '\0', n) != NULL) {
                    problem = "a NUL byte in a record line";
                } else {
                    char *copy = g_strndup(line, n);
                    PcmonRecord *r = parse_record(copy, number, error);
                    g_free(copy);
                    ok = r != NULL;
                    if (ok && !g_hash_table_add(paths, r->path)) {
                        problem = "a path that was already listed";
                        g_ptr_array_add(records, r); // freed with the others
                    } else if (ok) {
                        g_ptr_array_add(records, r);
                        open = r->kind == PCMON_REC_FILE || r->kind == PCMON_REC_EXTRA ? r : NULL;
                    }
                }
            }
        }
        if (problem != NULL) {
            g_set_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_FORMAT, "line %u: %s",
                        number, problem);
            ok = FALSE;
        }
    }
    g_hash_table_unref(paths);
    if (!ok) {
        g_ptr_array_unref(records);
        return NULL;
    }
    return records;
}
