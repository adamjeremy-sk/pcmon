// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Resolves paths under a root link by link, recording each link, and reads files with their errors.

#include "core/capture_tree.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/fsread.h"

#define MAX_FILE_BYTES (16 * 1024 * 1024) // far more than any file pcmon reads
#define MAX_LINKS 40                      // links followed for one path, as the kernel allows

struct PcmonCapTree {
    char *root;          // real path of the captured root
    GPtrArray *records;  // PcmonRecord*, in the order they were made
    GHashTable *by_path; // path -> its record (borrowed), so nothing is recorded twice
    int links;           // links followed for the current path
};

PcmonCapTree *pcmon_captree_new(const char *root, GError **error) {
    char *real = realpath(root, NULL);
    if (real == NULL || !g_file_test(real, G_FILE_TEST_IS_DIR)) {
        int err = real == NULL ? errno : ENOTDIR;
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(err), "%s: %s", root,
                    g_strerror(err));
        free(real);
        return NULL;
    }
    PcmonCapTree *t = g_new0(PcmonCapTree, 1);
    t->root = g_strdup(real);
    free(real);
    t->records = pcmon_record_array_new();
    t->by_path = g_hash_table_new(g_str_hash, g_str_equal);
    return t;
}

PcmonRecord *pcmon_captree_add(PcmonCapTree *tree, PcmonRecordKind kind, const char *path,
                               const char *data, gssize len) {
    PcmonRecord *r = pcmon_record_new(kind, path, data, len);
    g_ptr_array_add(tree->records, r);
    if (kind != PCMON_REC_COMMENT && kind != PCMON_REC_EXTRA) {
        g_hash_table_insert(tree->by_path, r->path, r);
    }
    return r;
}

GPtrArray *pcmon_captree_finish(PcmonCapTree *tree) {
    GPtrArray *records = tree->records;
    for (guint i = 0; i < records->len;) {
        const PcmonRecord *r = g_ptr_array_index(records, i);
        gboolean inside = FALSE;
        if (r->kind == PCMON_REC_DIR) {
            char *prefix = g_strconcat(r->path, "/", NULL);
            for (guint k = 0; k < records->len && !inside; k++) {
                const PcmonRecord *o = g_ptr_array_index(records, k);
                inside = o->kind != PCMON_REC_COMMENT && o->kind != PCMON_REC_EXTRA &&
                         g_str_has_prefix(o->path, prefix);
            }
            g_free(prefix);
        }
        if (inside) {
            g_ptr_array_remove_index(records, i);
        } else {
            i++;
        }
    }
    g_hash_table_unref(tree->by_path);
    g_free(tree->root);
    g_free(tree);
    return records;
}

static char *join(GPtrArray *parts) {
    g_ptr_array_add(parts, NULL);
    char *path = g_strjoinv("/", (char **)parts->pdata);
    g_ptr_array_remove_index(parts, parts->len - 1);
    return path;
}

// TARGET for a link at path that leads to dest (both relative to the root): "..", then names.
static char *relative_target(const char *path, const char *dest) {
    char **from = g_strsplit(path, "/", -1);
    char **to = g_strsplit(dest, "/", -1);
    guint folder = g_strv_length(from) - 1; // parts of the folder holding the link
    guint common = 0;
    while (common < folder && to[common] != NULL && strcmp(from[common], to[common]) == 0) {
        common++;
    }
    GString *out = g_string_new(NULL);
    for (guint i = common; i < folder; i++) {
        g_string_append(out, "../");
    }
    for (guint i = common; to[i] != NULL; i++) {
        g_string_append_printf(out, "%s/", to[i]);
    }
    if (out->len == 0) { // the link points to its own folder
        g_string_append_printf(out, "../%s/", from[folder - 1]);
    }
    g_string_truncate(out, out->len - 1);
    g_strfreev(from);
    g_strfreev(to);
    return g_string_free(out, FALSE);
}

// Whether rel (relative to the root, holding no links) is a folder.
static gboolean is_dir(const PcmonCapTree *t, const char *rel) {
    char *full = g_build_filename(t->root, rel, NULL);
    gboolean dir = g_file_test(full, G_FILE_TEST_IS_DIR);
    g_free(full);
    return dir;
}

static char *resolve(PcmonCapTree *t, const char *rel);

// Where the link at here (relative to the root) with this target leads, or NULL.
static char *destination(PcmonCapTree *t, const char *here, const char *target) {
    if (!g_path_is_absolute(target)) {
        char *folder = g_path_get_dirname(here);
        char *joined = g_build_filename(folder, target, NULL);
        char *dest = resolve(t, joined);
        g_free(joined);
        g_free(folder);
        return dest;
    }
    gsize n = strcmp(t->root, "/") == 0 ? 0 : strlen(t->root);
    gboolean inside = strncmp(target, t->root, n) == 0 && target[n] == '/';
    return inside ? resolve(t, target + n + 1) : NULL;
}

// When the last part of real is a link: records it and replaces real by where it leads.
// FALSE when that is nowhere usable.
static gboolean follow(PcmonCapTree *t, GPtrArray *real) {
    char *here = join(real);
    char *full = g_build_filename(t->root, here, NULL);
    struct stat st;
    gboolean ok = lstat(full, &st) == 0;
    if (ok && S_ISLNK(st.st_mode)) {
        char *target = ++t->links <= MAX_LINKS ? g_file_read_link(full, NULL) : NULL;
        char *dest = target != NULL ? destination(t, here, target) : NULL;
        ok = dest != NULL;
        if (ok && !g_hash_table_contains(t->by_path, here)) {
            // The kernel's own text is kept when it is in the safe form, else the shortest one.
            char *text = pcmon_capture_target_ok(here, target) ? g_strdup(target)
                                                               : relative_target(here, dest);
            pcmon_captree_add(t, PCMON_REC_LINK, here, text, -1);
            g_free(text);
            if (is_dir(t, dest) && !g_hash_table_contains(t->by_path, dest)) {
                pcmon_captree_add(t, PCMON_REC_DIR, dest, NULL, 0);
            }
        }
        if (ok) {
            g_ptr_array_set_size(real, 0);
            char **parts = g_strsplit(dest, "/", -1);
            for (char **p = parts; *p != NULL; p++) {
                g_ptr_array_add(real, g_strdup(*p));
            }
            g_strfreev(parts);
        }
        g_free(dest);
        g_free(target);
    }
    g_free(full);
    g_free(here);
    return ok;
}

static char *resolve(PcmonCapTree *t, const char *rel) {
    GPtrArray *real = g_ptr_array_new_with_free_func(g_free);
    char **parts = g_strsplit(rel, "/", -1);
    gboolean ok = TRUE;
    for (guint i = 0; ok && parts[i] != NULL; i++) {
        if (parts[i][0] == '\0' || strcmp(parts[i], ".") == 0) {
            continue;
        }
        if (strcmp(parts[i], "..") == 0) {
            // As in the kernel, ".." works only after a folder ("file/.." fails), and never
            // above the root. real holds no links, so testing it follows none.
            char *here = join(real);
            ok = real->len > 0 && is_dir(t, here);
            g_free(here);
            if (ok) {
                g_ptr_array_remove_index(real, real->len - 1);
            }
            continue;
        }
        g_ptr_array_add(real, g_strdup(parts[i]));
        ok = follow(t, real);
    }
    g_strfreev(parts);
    const char *top = real->len >= 2 ? g_ptr_array_index(real, 0) : "";
    char *out = ok && (strcmp(top, "sys") == 0 || strcmp(top, "proc") == 0) ? join(real) : NULL;
    g_ptr_array_unref(real);
    return out;
}

char *pcmon_captree_real_path(PcmonCapTree *tree, const char *rel) {
    tree->links = 0;
    return resolve(tree, rel);
}

static char *error_name(int err) {
    static const struct {
        int code;
        const char *name;
    } kNames[] = {
        {EACCES, "EACCES"},       {EPERM, "EPERM"},     {EIO, "EIO"},
        {ENODATA, "ENODATA"},     {EINVAL, "EINVAL"},   {EAGAIN, "EAGAIN"},
        {EBUSY, "EBUSY"},         {ENXIO, "ENXIO"},     {ENODEV, "ENODEV"},
        {ETIMEDOUT, "ETIMEDOUT"}, {EISDIR, "EISDIR"},   {EFBIG, "EFBIG"},
        {ELOOP, "ELOOP"},         {ENOTDIR, "ENOTDIR"}, {EOPNOTSUPP, "EOPNOTSUPP"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(kNames); i++) {
        if (kNames[i].code == err) {
            return g_strdup(kNames[i].name);
        }
    }
    return err < 0 ? g_strdup("not-a-regular-file") : g_strdup_printf("errno-%d", err);
}

// Reads a whole file into out: 0, or the errno that stopped it (-1: a FIFO or device, not read,
// as reading it could block or never end).
static int read_file(const char *path, GString *out) {
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return errno;
    }
    struct stat st;
    int err = fstat(fd, &st) == 0 ? 0 : errno;
    if (err == 0 && !S_ISREG(st.st_mode)) {
        err = S_ISDIR(st.st_mode) ? EISDIR : -1;
    }
    while (err == 0) {
        char buffer[4096];
        ssize_t n = read(fd, buffer, sizeof buffer);
        if (n > 0 && out->len + (gsize)n > MAX_FILE_BYTES) {
            err = EFBIG;
        } else if (n > 0) {
            g_string_append_len(out, buffer, n);
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            err = errno;
        }
    }
    close(fd);
    return err;
}

PcmonRecord *pcmon_captree_file(PcmonCapTree *tree, const char *rel) {
    char *real = pcmon_captree_real_path(tree, rel);
    PcmonRecord *r = real != NULL ? g_hash_table_lookup(tree->by_path, real) : NULL;
    if (real != NULL && r == NULL) {
        char *full = g_build_filename(tree->root, real, NULL);
        GString *data = g_string_new(NULL);
        int err = read_file(full, data);
        if (err == 0) {
            r = pcmon_captree_add(tree, PCMON_REC_FILE, real, data->str, (gssize)data->len);
        } else if (err != ENOENT) { // ENOENT: it went away in the meantime
            char *reason = error_name(err);
            r = pcmon_captree_add(tree, PCMON_REC_UNREADABLE, real, reason, -1);
            g_free(reason);
        }
        g_string_free(data, TRUE);
        g_free(full);
    }
    g_free(real);
    return r;
}

PcmonRecord *pcmon_captree_file_in(PcmonCapTree *tree, const char *folder, const char *name) {
    char *rel = g_build_filename(folder, name, NULL);
    PcmonRecord *r = pcmon_captree_file(tree, rel);
    g_free(rel);
    return r;
}

GPtrArray *pcmon_captree_glob(PcmonCapTree *tree, const char *rel, const char *pattern) {
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    char *real = pcmon_captree_real_path(tree, rel);
    char *full = real != NULL ? g_build_filename(tree->root, real, NULL) : NULL;
    GPtrArray *found = full != NULL ? pcmon_glob_dir(full, pattern) : g_ptr_array_new();
    for (guint i = 0; i < found->len; i++) {
        char *name = g_path_get_basename(g_ptr_array_index(found, i));
        g_ptr_array_add(out, g_build_filename(real, name, NULL));
        g_free(name);
    }
    g_ptr_array_unref(found);
    g_free(full);
    g_free(real);
    return out;
}
