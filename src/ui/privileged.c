// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Finds pkexec and the helper, runs them with GSubprocess and words the outcome for the user.

#include "ui/privileged.h"

#include <stdlib.h>
#include <string.h>

#define HELPER_NAME "pcmon-swap-helper"
#define HELPER_PREFIX HELPER_NAME ": "

struct PcmonPrivileged {
    char *pkexec; // full path, or NULL when not installed
    char *helper; // full path without symlinks or "..", or NULL when not found
};

// path with symlinks and ".." resolved, when it is an executable file; NULL otherwise.
// pkexec picks the polkit action by comparing this exact path with the policy's.
static char *executable(const char *path) {
    char *real = realpath(path, NULL);
    char *found = NULL;
    if (real != NULL && g_file_test(real, G_FILE_TEST_IS_REGULAR) &&
        g_file_test(real, G_FILE_TEST_IS_EXECUTABLE)) {
        found = g_strdup(real);
    }
    free(real);
    return found;
}

#ifdef PCMON_BUILD_DIR
// Whether exe lies in the build tree pcmon was built in. Only then is the helper there used:
// an installed pcmon must never run, as root, whatever later appears at a path where it was
// once built (tools/install.sh, run as root, builds in a temporary folder).
static gboolean in_build_tree(const char *exe) {
    char *build = realpath(PCMON_BUILD_DIR, NULL);
    gboolean inside = build != NULL && g_str_has_prefix(exe, build) && exe[strlen(build)] == '/';
    free(build);
    return inside;
}
#endif

static char *find_helper(void) {
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe == NULL) {
        return NULL;
    }
    char *dir = g_path_get_dirname(exe);
    // The install rule puts it in ${CMAKE_INSTALL_LIBEXECDIR}/pcmon, next to bin/.
    char *installed = g_build_filename(dir, "..", "libexec", "pcmon", HELPER_NAME, NULL);
    char *found = executable(installed);
#ifdef PCMON_BUILD_DIR
    if (found == NULL && in_build_tree(exe)) {
        found = executable(PCMON_HELPER_BUILD_PATH);
    }
#endif
    g_free(installed);
    g_free(dir);
    g_free(exe);
    return found;
}

PcmonPrivileged *pcmon_privileged_new(void) {
    PcmonPrivileged *p = g_new0(PcmonPrivileged, 1);
    p->pkexec = g_find_program_in_path("pkexec");
    p->helper = find_helper();
    return p;
}

void pcmon_privileged_free(PcmonPrivileged *privileged) {
    if (privileged == NULL) {
        return;
    }
    g_free(privileged->pkexec);
    g_free(privileged->helper);
    g_free(privileged);
}

const char *pcmon_privileged_unavailable(const PcmonPrivileged *privileged) {
    if (privileged->pkexec == NULL) {
        return "pkexec is not installed (on Ubuntu: sudo apt install pkexec)";
    }
    if (privileged->helper == NULL) {
        return HELPER_NAME " was not found next to pcmon; reinstall pcmon";
    }
    return NULL;
}

// What the helper and pkexec wrote to stderr, as valid UTF-8 (a path can hold any bytes),
// without the helper's "pcmon-swap-helper: " at the start of its lines.
static char *stderr_text(GBytes *bytes) {
    gsize size = 0;
    const char *data = bytes != NULL ? g_bytes_get_data(bytes, &size) : NULL;
    char *text = g_utf8_make_valid(data != NULL ? data : "", data != NULL ? (gssize)size : 0);
    char **lines = g_strsplit(g_strstrip(text), "\n", -1);
    for (char **line = lines; *line != NULL; line++) {
        if (g_str_has_prefix(*line, HELPER_PREFIX)) {
            memmove(*line, *line + strlen(HELPER_PREFIX),
                    strlen(*line) - strlen(HELPER_PREFIX) + 1);
        }
    }
    char *joined = g_strjoinv("\n", lines);
    g_strfreev(lines);
    g_free(text);
    return joined;
}

// NULL on success, otherwise the message to show. pkexec exits 126 when the password dialog was
// dismissed and 127 when authorization failed or no polkit agent is running; the helper itself
// uses 2 to 5 and explains itself on stderr.
static char *outcome(GSubprocess *proc, GBytes *err) {
    if (!g_subprocess_get_if_exited(proc)) {
        return g_strdup_printf("The helper was stopped by signal %d",
                               g_subprocess_get_term_sig(proc));
    }
    int status = g_subprocess_get_exit_status(proc);
    if (status == 0) {
        return NULL;
    }
    char *text = stderr_text(err);
    const char *message = NULL;
    if (strstr(text, "No authentication agent") != NULL) {
        message = "No password prompt is available (no polkit agent running)";
    } else if (status == 126) {
        message = "Cancelled";
    } else if (status == 127 && strstr(text, "Not authorized") != NULL) {
        message = "Not authorized";
    }
    if (message != NULL) {
        g_free(text);
        return g_strdup(message);
    }
    if (text[0] == '\0') {
        g_free(text);
        return g_strdup_printf("Failed (exit status %d)", status);
    }
    return text;
}

typedef struct {
    GCancellable *cancellable; // a reference, or NULL
    PcmonPrivilegedDone done;
    gpointer user_data;
} Run;

static void on_finished(GObject *source, GAsyncResult *result, gpointer data) {
    Run *run = data;
    GBytes *err = NULL;
    GError *error = NULL;
    gboolean ok = g_subprocess_communicate_finish(G_SUBPROCESS(source), result, NULL, &err, &error);
    // Cancelled means the window is gone: touch nothing of it.
    if (!g_cancellable_is_cancelled(run->cancellable)) {
        char *message = ok ? outcome(G_SUBPROCESS(source), err)
                           : g_strdup_printf("Lost track of the helper: %s", error->message);
        run->done(message, run->user_data);
        g_free(message);
    }
    g_clear_error(&error);
    if (err != NULL) {
        g_bytes_unref(err);
    }
    g_clear_object(&run->cancellable);
    g_free(run);
}

void pcmon_privileged_run(const PcmonPrivileged *privileged, const char *const *args,
                          GCancellable *cancellable, PcmonPrivilegedDone done, gpointer user_data) {
    const char *why = pcmon_privileged_unavailable(privileged);
    if (why != NULL) {
        done(why, user_data);
        return;
    }
    GPtrArray *argv = g_ptr_array_new();
    g_ptr_array_add(argv, privileged->pkexec);
    // No password prompt in the terminal pcmon may have been started from: without the
    // desktop's polkit agent, pkexec fails instead (and says so).
    g_ptr_array_add(argv, "--disable-internal-agent");
    g_ptr_array_add(argv, privileged->helper);
    for (gsize i = 0; args[i] != NULL; i++) {
        g_ptr_array_add(argv, (gpointer)args[i]);
    }
    g_ptr_array_add(argv, NULL);
    GError *error = NULL;
    GSubprocess *proc = g_subprocess_newv(
        (const char *const *)argv->pdata,
        G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    g_ptr_array_unref(argv);
    if (proc == NULL) {
        char *message = g_strdup_printf("Could not start pkexec: %s", error->message);
        done(message, user_data);
        g_free(message);
        g_error_free(error);
        return;
    }
    Run *run = g_new0(Run, 1);
    run->cancellable = cancellable != NULL ? g_object_ref(cancellable) : NULL;
    run->done = done;
    run->user_data = user_data;
    // Reads stderr until the helper exits. Cancelling only stops the reading: the helper runs
    // on, and SIGPIPE cannot stop it (it ignores it), even after pcmon has quit.
    g_subprocess_communicate_async(proc, NULL, cancellable, on_finished, run);
    g_object_unref(proc); // the pending call keeps its own reference
}
