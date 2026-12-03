// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Loads a capture: makes its files, links and folders under a folder, never writing through a link.

#include "core/capture.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/capture_text.h"

static gboolean fail(GError **error, int err, const char *path) {
    // ELOOP and ENOTDIR come from O_NOFOLLOW and O_DIRECTORY on the way to path.
    const char *why = err == ELOOP || err == ENOTDIR ? "a folder on its way is a link or a file"
                                                     : g_strerror(err);
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(err), "%s: %s", path, why);
    return FALSE;
}

// The folder that holds path below root_fd, made where missing; each part is opened with
// O_NOFOLLOW, so a link on the way is refused. -1 with error set on failure.
static int open_parent(int root_fd, const char *path, GError **error) {
    char **parts = g_strsplit(path, "/", -1);
    guint count = g_strv_length(parts);
    int fd = fcntl(root_fd, F_DUPFD_CLOEXEC, 0);
    int err = fd < 0 ? errno : 0;
    for (guint i = 0; fd >= 0 && i + 1 < count; i++) {
        if (mkdirat(fd, parts[i], 0755) != 0 && errno != EEXIST) {
            err = errno;
            close(fd);
            fd = -1;
            break;
        }
        int next = openat(fd, parts[i], O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        err = next < 0 ? errno : 0;
        close(fd);
        fd = next;
    }
    g_strfreev(parts);
    if (fd < 0) {
        fail(error, err, path);
    }
    return fd;
}

// A new file (never an existing one or a link) holding data.
static int write_new(int folder, const char *name, const GString *data) {
    int fd = openat(folder, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        return errno;
    }
    int err = 0;
    for (gsize done = 0; done < data->len && err == 0;) {
        ssize_t n = write(fd, data->str + done, data->len - done);
        if (n >= 0) {
            done += (gsize)n;
        } else if (errno != EINTR) {
            err = errno;
        }
    }
    if (close(fd) != 0 && err == 0) {
        err = errno;
    }
    return err;
}

static gboolean make_record(int root_fd, const PcmonRecord *r, GError **error) {
    char *path =
        r->kind == PCMON_REC_EXTRA ? g_build_filename("extra", r->path, NULL) : g_strdup(r->path);
    int folder = open_parent(root_fd, path, error);
    if (folder < 0) {
        g_free(path);
        return FALSE;
    }
    const char *name = strrchr(path, '/') + 1; // every path has a folder part
    int err = 0;
    struct stat st;
    switch (r->kind) {
    case PCMON_REC_FILE:
    case PCMON_REC_EXTRA:
        err = write_new(folder, name, r->data);
        break;
    case PCMON_REC_LINK:
        err = symlinkat(r->data->str, folder, name) == 0 ? 0 : errno;
        break;
    case PCMON_REC_DIR: // the folder may already be there, made for something inside it
        err = mkdirat(folder, name, 0755) == 0 ? 0 : errno;
        if (err == EEXIST && fstatat(folder, name, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISDIR(st.st_mode)) {
            err = 0;
        }
        break;
    case PCMON_REC_UNREADABLE: // reading a folder fails, for root as well
        err = mkdirat(folder, name, 0755) == 0 ? 0 : errno;
        break;
    case PCMON_REC_COMMENT:
        break;
    }
    close(folder);
    gboolean ok = err == 0 || fail(error, err, path);
    g_free(path);
    return ok;
}

// Opens dir, made when missing; it must be an empty folder. -1 with error set on failure.
static int open_empty_dir(const char *dir, GError **error) {
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        fail(error, errno, dir);
        return -1;
    }
    GDir *listing = g_dir_open(dir, 0, error);
    if (listing == NULL) {
        return -1;
    }
    gboolean empty = g_dir_read_name(listing) == NULL;
    g_dir_close(listing);
    if (!empty) {
        g_set_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_NOT_EMPTY,
                    "%s: not empty; a capture is only loaded into an empty or new folder", dir);
        return -1;
    }
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        fail(error, errno, dir);
    }
    return fd;
}

gboolean pcmon_capture_load(const char *file, const char *dir, GError **error) {
    char *text = NULL;
    gsize len = 0;
    if (!g_file_get_contents(file, &text, &len, error)) {
        return FALSE;
    }
    GPtrArray *records = pcmon_capture_text_parse(text, len, error);
    g_free(text);
    if (records == NULL) {
        g_prefix_error(error, "%s: ", file);
        return FALSE;
    }
    int fd = open_empty_dir(dir, error);
    gboolean ok = fd >= 0;
    for (guint i = 0; ok && i < records->len; i++) {
        ok = make_record(fd, g_ptr_array_index(records, i), error);
    }
    if (fd >= 0) {
        close(fd);
    }
    if (!ok && fd >= 0) {
        g_prefix_error(error, "%s: ", dir);
    }
    g_ptr_array_unref(records);
    return ok;
}
