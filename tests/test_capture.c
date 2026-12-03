// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for captures: the text format, exact round trips, link handling and refused captures.

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "core/capture.h"
#include "core/json.h"
#include "core/sensors.h"
#include "fixture.h"

static char *json_of(const char *root) {
    PcmonSensors *sensors = pcmon_sensors_new(root);
    PcmonSnapshot *snap = pcmon_sensors_collect(sensors);
    char *json = pcmon_snapshot_to_json(snap);
    pcmon_snapshot_free(snap);
    pcmon_sensors_free(sensors);
    return json;
}

// A new temporary file holding a capture of root; the caller unlinks and frees it.
static char *capture_of(const char *root) {
    char *file = NULL;
    int fd = g_file_open_tmp("pcmon-capture-XXXXXX.txt", &file, NULL);
    g_assert_cmpint(fd, >=, 0);
    close(fd);
    GError *error = NULL;
    g_assert_true(pcmon_capture_write(root, file, &error));
    g_assert_no_error(error);
    return file;
}

static char *read_all(const char *path, gsize *len) {
    char *text = NULL;
    g_assert_true(g_file_get_contents(path, &text, len, NULL));
    return text;
}

static char *text_of_capture(const char *root) {
    char *file = capture_of(root);
    char *text = read_all(file, NULL);
    g_unlink(file);
    g_free(file);
    return text;
}

// Captures root and loads the capture into a new temporary folder.
static char *round_trip(const char *root) {
    char *file = capture_of(root);
    char *copy = pcmon_fixture_load(file);
    g_assert_nonnull(copy);
    g_unlink(file);
    g_free(file);
    return copy;
}

static void assert_same_bytes(const char *root_a, const char *root_b, const char *rel) {
    char *a = g_build_filename(root_a, rel, NULL);
    char *b = g_build_filename(root_b, rel, NULL);
    gsize len_a = 0, len_b = 0;
    char *text_a = read_all(a, &len_a);
    char *text_b = read_all(b, &len_b);
    g_assert_cmpmem(text_a, len_a, text_b, len_b);
    g_free(text_a);
    g_free(text_b);
    g_free(a);
    g_free(b);
}

// The fake machine of the other tests, captured and loaded again, reads exactly the same, and a
// capture of the loaded tree is the same text.
static void test_fixture_round_trip(void) {
    char *root = pcmon_fixture_make();
    char *copy = round_trip(root);
    char *json = json_of(root);
    char *json_copy = json_of(copy);
    g_assert_cmpstr(json_copy, ==, json);
    char *text = text_of_capture(root);
    char *text_copy = text_of_capture(copy);
    g_assert_cmpstr(text_copy, ==, text);
    g_free(text);
    g_free(text_copy);
    g_free(json);
    g_free(json_copy);
    pcmon_fixture_remove(copy);
    pcmon_fixture_remove(root);
}

#define HW "sys/class/hwmon/hwmon0/"

// Contents that a line-based format could get wrong come back byte for byte.
static void test_odd_contents_round_trip(void) {
    static const struct {
        const char *path;
        const char *content;
        gssize len;
    } kFiles[] = {
        {HW "name", "coretemp", -1}, // no newline at the end
        {HW "temp1_input", "41000\n", -1},
        {HW "temp1_label", "Package\nid 0\n", -1},                 // a newline inside
        {HW "temp1_crit", "", -1},                                 // empty
        {HW "temp1_max", "\n", -1},                                // only a newline
        {HW "fan1_input", "900\n\n", -1},                          // an empty last line
        {HW "fan1_label", "| a\n# b\n\\ no newline at end\n", -1}, // lines that look like format
        {HW "fan3_input", "0\r\n", -1},                            // CRLF
        {HW "fan3_label", "with\0nul", 8},                         // a NUL byte
        {"proc/meminfo", "MemTotal:  1000 kB\nMemAvailable: 400 kB", -1},
    };
    char *root = g_dir_make_tmp("pcmon-odd-XXXXXX", NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(kFiles); i++) {
        char *path = g_build_filename(root, kFiles[i].path, NULL);
        char *dir = g_path_get_dirname(path);
        g_mkdir_with_parents(dir, 0755);
        g_assert_true(g_file_set_contents(path, kFiles[i].content, kFiles[i].len, NULL));
        g_free(dir);
        g_free(path);
    }
    // A file that cannot be read: a folder named like one fails to read for root as well.
    char *unreadable = g_build_filename(root, HW "fan2_input", NULL);
    g_assert_cmpint(g_mkdir(unreadable, 0755), ==, 0);
    char *nothing = NULL;
    g_assert_false(g_file_get_contents(unreadable, &nothing, NULL, NULL));
    g_assert_null(nothing);

    char *text = text_of_capture(root);
    g_assert_nonnull(strstr(text, "unreadable " HW "fan2_input EISDIR\n"));
    g_assert_nonnull(strstr(text, "file " HW "temp1_label\n|Package\n|id 0\nfile "));
    char *copy = round_trip(root);
    for (gsize i = 0; i < G_N_ELEMENTS(kFiles); i++) {
        assert_same_bytes(root, copy, kFiles[i].path);
    }
    char *copied_unreadable = g_build_filename(copy, HW "fan2_input", NULL);
    g_assert_true(g_file_test(copied_unreadable, G_FILE_TEST_IS_DIR));
    char *json = json_of(root);
    char *json_copy = json_of(copy);
    g_assert_cmpstr(json_copy, ==, json);
    g_assert_nonnull(strstr(json, "\"label\": \"Package\\nid 0\""));
    g_free(json);
    g_free(json_copy);
    g_free(copied_unreadable);
    g_free(unreadable);
    g_free(text);
    pcmon_fixture_remove(copy);
    pcmon_fixture_remove(root);
}

// The exact text: links at their real place with the kernel's target, "|" lines, the
// no-newline marker, escaped bytes, and proc/stat and proc/cpuinfo cut down to one line.
static void test_text_format(void) {
    char *root = g_dir_make_tmp("pcmon-text-XXXXXX", NULL);
    pcmon_fixture_link(root, "sys/class/hwmon/hwmon0", "../../devices/platform/x.0/hwmon/hwmon0");
    pcmon_fixture_write(root, "sys/devices/platform/x.0/hwmon/hwmon0/name", "x");
    pcmon_fixture_write(root, "sys/devices/platform/x.0/hwmon/hwmon0/fan1_input", "1\n2\n");
    pcmon_fixture_write(root, "sys/devices/platform/x.0/hwmon/hwmon0/fan1_label", "");
    pcmon_fixture_write(root, "sys/devices/platform/x.0/hwmon/hwmon0/power1_input", "5\n");
    pcmon_fixture_link(root, "sys/devices/platform/x.0/hwmon/hwmon0/device", "../../../x.0");
    pcmon_fixture_link(root, "sys/class/drm/card0", "../../devices/odd dev\\x/drm/card0");
    pcmon_fixture_link(root, "sys/devices/odd dev\\x/drm/card0/device", "../..");
    pcmon_fixture_write(root, "sys/devices/odd dev\\x/vendor", "0x1234\n");
    pcmon_fixture_write(root, "sys/class/drm/card0-DP-1/status", "connected\n");
    pcmon_fixture_write(root, "proc/stat", "cpu  1 2 3 4\ncpu0 1 2 3 4\nintr 99\n");
    pcmon_fixture_write(root, "proc/cpuinfo", "processor\t: 0\nmodel name\t: A\nmodel name\t: B\n");
    char *text = text_of_capture(root);
    g_assert_true(g_str_has_prefix(text, "pcmon-capture 1\n# "));
    g_assert_nonnull(strstr(text, "made by pcmon "));
    g_assert_nonnull(strstr(text, "\nfile proc/stat\n|cpu  1 2 3 4\nfile proc/cpuinfo\n"
                                  "|model name\t: A\n"));
    g_assert_nonnull(strstr(text, "\nlink sys/class/hwmon/hwmon0 "
                                  "../../devices/platform/x.0/hwmon/hwmon0\n"
                                  "file sys/devices/platform/x.0/hwmon/hwmon0/name\n"
                                  "|x\n"
                                  "\\ no newline at end\n"
                                  "file sys/devices/platform/x.0/hwmon/hwmon0/fan1_input\n"
                                  "|1\n"
                                  "|2\n"
                                  "file sys/devices/platform/x.0/hwmon/hwmon0/fan1_label\n"
                                  "link sys/devices/platform/x.0/hwmon/hwmon0/device "
                                  "../../../x.0\n"));
    g_assert_nonnull(strstr(text, "\nlink sys/class/drm/card0 "
                                  "../../devices/odd\\x20dev\\x5cx/drm/card0\n"));
    g_assert_nonnull(strstr(text, "\nfile sys/devices/odd\\x20dev\\x5cx/vendor\n|0x1234\n"));
    g_assert_null(strstr(text, "power1_input")); // pcmon does not read it
    g_assert_null(strstr(text, "card0-DP-1"));   // a connector
    g_assert_null(strstr(text, "intr"));
    g_assert_null(strstr(text, "\nextra ")); // helper programs run only for "/"
    g_free(text);
    pcmon_fixture_remove(root);
}

// Links in odd forms are written in the safe form; links that lead out of the tree or nowhere
// are left out; a folder a link points to is kept even when nothing in it is.
static void test_links(void) {
    char *root = g_dir_make_tmp("pcmon-links-XXXXXX", NULL);
    char *real_root = realpath(root, NULL); // an absolute target counts only below the real root
    char *absolute = g_build_filename(real_root, "sys/devices/virtual/thermal/thermal_zone0", NULL);
    free(real_root);
    pcmon_fixture_link(root, "sys/class/thermal/thermal_zone0", absolute);
    pcmon_fixture_link(root, "sys/class/thermal/thermal_zone1",
                       "../../devices/./virtual/../virtual/thermal/thermal_zone1");
    pcmon_fixture_link(root, "sys/class/thermal/thermal_zone2", "/etc");
    pcmon_fixture_link(root, "sys/class/thermal/thermal_zone3", "../../devices/missing");
    for (int i = 0; i < 4; i++) {
        char *type = g_strdup_printf("sys/devices/virtual/thermal/thermal_zone%d/type", i);
        pcmon_fixture_write(root, type, "x86_pkg_temp\n");
        g_free(type);
    }
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon0/name", "nct6687\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon0/fan1_input", "800\n");
    pcmon_fixture_link(root, "sys/class/hwmon/hwmon0/device", "../../../devices/platform/nct.1");
    char *empty = g_build_filename(root, "sys/devices/platform/nct.1", NULL);
    g_assert_cmpint(g_mkdir_with_parents(empty, 0755), ==, 0);
    g_free(empty);
    char *text = text_of_capture(root);
    g_assert_nonnull(strstr(text, "\nlink sys/class/thermal/thermal_zone0 "
                                  "../../devices/virtual/thermal/thermal_zone0\n"));
    g_assert_nonnull(strstr(text, "\nlink sys/class/thermal/thermal_zone1 "
                                  "../../devices/virtual/thermal/thermal_zone1\n"));
    g_assert_null(strstr(text, "thermal_zone2"));
    g_assert_null(strstr(text, "thermal_zone3"));
    g_assert_nonnull(strstr(text, "\nlink sys/class/hwmon/hwmon0/device "
                                  "../../../devices/platform/nct.1\n"
                                  "dir sys/devices/platform/nct.1\n"));
    // The second fan chip named nct6687 makes the ids name the device, read through the link.
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon1/name", "nct6687\n");
    pcmon_fixture_write(root, "sys/class/hwmon/hwmon1/fan1_input", "900\n");
    char *copy = round_trip(root);
    char *json = json_of(root);
    char *json_copy = json_of(copy);
    g_assert_cmpstr(json_copy, ==, json);
    g_assert_nonnull(strstr(json, "\"id\": \"nct6687@nct.1/fan1\""));
    g_free(json);
    g_free(json_copy);
    g_free(text);
    g_free(absolute);
    pcmon_fixture_remove(copy);
    pcmon_fixture_remove(root);
}

// Loads text as a capture into a new empty folder. FALSE with error set when it is refused.
static gboolean load_text(const char *text, char **dir, GError **error) {
    char *file = NULL;
    int fd = g_file_open_tmp("pcmon-capture-XXXXXX.txt", &file, NULL);
    g_assert_cmpint(fd, >=, 0);
    close(fd);
    g_assert_true(g_file_set_contents(file, text, -1, NULL));
    *dir = g_dir_make_tmp("pcmon-load-XXXXXX", NULL);
    gboolean ok = pcmon_capture_load(file, *dir, error);
    g_unlink(file);
    g_free(file);
    return ok;
}

static gboolean folder_is_empty(const char *dir) {
    GDir *listing = g_dir_open(dir, 0, NULL);
    gboolean empty = listing != NULL && g_dir_read_name(listing) == NULL;
    g_dir_close(listing);
    return empty;
}

// Anything malformed, or that could reach outside the folder, is refused before anything is
// written.
static void test_bad_captures_are_refused(void) {
    static const char *const kBad[] = {
        "",
        "hello\n",
        "pcmon-capture 2\n",
        "pcmon-capture 1\r\nfile sys/a/b\r\n",
        "pcmon-capture 1\nfrobnicate sys/a/b\n",
        "pcmon-capture 1\nfile sys/a/b c\n",
        "pcmon-capture 1\nlink sys/a/b\n",
        "pcmon-capture 1\nunreadable sys/a/b\n",
        "pcmon-capture 1\nfile /etc/passwd\n|x\n",
        "pcmon-capture 1\nfile etc/passwd\n|x\n",
        "pcmon-capture 1\nfile sys\n",
        "pcmon-capture 1\nfile sys/../../x\n",
        "pcmon-capture 1\nfile sys/\\x2e\\x2e/x\n",
        "pcmon-capture 1\nfile sys/a//b\n",
        "pcmon-capture 1\nfile sys/a\\x00b\n",
        "pcmon-capture 1\nfile sys/a\\xzz\n",
        "pcmon-capture 1\nfile sys/a\tb\n",
        "pcmon-capture 1\nlink sys/a /etc\n",
        "pcmon-capture 1\nlink sys/a ../../x\n",
        "pcmon-capture 1\nlink sys/a/up ../..\nlink sys/a/out up/../../x\n",
        "pcmon-capture 1\nlink sys/a ./b\n",
        "pcmon-capture 1\nextra ../x\n",
        "pcmon-capture 1\nextra a/b\n",
        "pcmon-capture 1\n|stray\n",
        "pcmon-capture 1\nfile sys/a/b\n\\ no newline at end\n",
        "pcmon-capture 1\nfile sys/a/b\n|x\n\\ no newline at end\n|y\n",
        "pcmon-capture 1\nfile sys/a/b\n|x\n# comment\n|y\n",
        "pcmon-capture 1\nfile sys/a/b\nfile sys/a/b\n",
        "pcmon-capture 1\ndir sys/a\nlink sys/a ../b\n",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(kBad); i++) {
        char *dir = NULL;
        GError *error = NULL;
        g_test_message("capture %" G_GSIZE_FORMAT ": %s", i, kBad[i]);
        g_assert_false(load_text(kBad[i], &dir, &error));
        g_assert_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_FORMAT);
        g_assert_true(folder_is_empty(dir));
        g_error_free(error);
        pcmon_fixture_remove(dir);
    }
}

// A file whose folder is a link is not written through the link; nothing lands outside.
static void test_never_writes_through_a_link(void) {
    char *dir = NULL;
    GError *error = NULL;
    g_assert_false(
        load_text("pcmon-capture 1\nlink sys/a ../sys/b\nfile sys/a/x\n|1\n", &dir, &error));
    g_assert_nonnull(error); // ENOTDIR or ELOOP, as the kernel reports O_NOFOLLOW on the way
    g_assert_true(error->domain == G_FILE_ERROR);
    g_assert_nonnull(strstr(error->message, "sys/a/x: a folder on its way is a link"));
    char *b = g_build_filename(dir, "sys", "b", NULL);
    g_assert_false(g_file_test(b, G_FILE_TEST_EXISTS));
    g_free(b);
    g_error_free(error);
    pcmon_fixture_remove(dir);
}

static void test_folder_must_be_empty(void) {
    char *capture = g_build_filename(PCMON_TEST_MACHINES, "ryzen-desktop.txt", NULL);
    char *dir = g_dir_make_tmp("pcmon-full-XXXXXX", NULL);
    pcmon_fixture_write(dir, "notes.txt", "mine\n");
    GError *error = NULL;
    g_assert_false(pcmon_capture_load(capture, dir, &error));
    g_assert_error(error, PCMON_CAPTURE_ERROR, PCMON_CAPTURE_ERROR_NOT_EMPTY);
    g_error_free(error);
    // A folder that does not exist yet is made.
    char *fresh = g_build_filename(dir, "new", "tree", NULL);
    g_assert_true(pcmon_capture_load(capture, fresh, NULL));
    g_free(fresh);
    g_free(capture);
    pcmon_fixture_remove(dir);
}

static void test_extra_blocks(void) {
    char *dir = NULL;
    g_assert_true(load_text("pcmon-capture 1\n# helpers\nextra nvidia-smi\n|a, b\n|c\n"
                            "\\ no newline at end\nextra lspci:0000:01:00.0\n|x\n",
                            &dir, NULL));
    char *smi = g_build_filename(dir, "extra", "nvidia-smi", NULL);
    gsize len = 0;
    char *text = read_all(smi, &len);
    g_assert_cmpmem(text, len, "a, b\nc", 6);
    g_free(text);
    g_free(smi);
    pcmon_fixture_remove(dir);
}

// Every capture in tests/machines loads, and a capture of the loaded tree reads the same.
static void test_every_machine_round_trips(void) {
    GDir *listing = g_dir_open(PCMON_TEST_MACHINES, 0, NULL);
    g_assert_nonnull(listing);
    guint count = 0;
    const char *name;
    while ((name = g_dir_read_name(listing)) != NULL) {
        if (!g_str_has_suffix(name, ".txt")) {
            continue;
        }
        g_test_message("machine %s", name);
        char *root = pcmon_fixture_load_machine(name);
        g_assert_nonnull(root);
        char *copy = round_trip(root);
        char *json = json_of(root);
        char *json_copy = json_of(copy);
        g_assert_cmpstr(json_copy, ==, json);
        g_free(json);
        g_free(json_copy);
        pcmon_fixture_remove(copy);
        pcmon_fixture_remove(root);
        count++;
    }
    g_dir_close(listing);
    g_assert_cmpuint(count, >=, 3);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/capture/fixture_round_trip", test_fixture_round_trip);
    g_test_add_func("/capture/odd_contents_round_trip", test_odd_contents_round_trip);
    g_test_add_func("/capture/text_format", test_text_format);
    g_test_add_func("/capture/links", test_links);
    g_test_add_func("/capture/bad_captures_are_refused", test_bad_captures_are_refused);
    g_test_add_func("/capture/never_writes_through_a_link", test_never_writes_through_a_link);
    g_test_add_func("/capture/folder_must_be_empty", test_folder_must_be_empty);
    g_test_add_func("/capture/extra_blocks", test_extra_blocks);
    g_test_add_func("/capture/every_machine_round_trips", test_every_machine_round_trips);
    return g_test_run();
}
