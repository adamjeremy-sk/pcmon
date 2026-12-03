// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the swap rules shared with the root helper: meminfo, /proc/swaps, fit, swappiness.

#include <string.h>
#include <sys/swap.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "core/json.h"
#include "core/ram.h"
#include "core/swapplan.h"
#include "fixture.h"

#define KIB 1024ULL
#define MIB (1024ULL * KIB)
#define GIB (1024ULL * MIB)

#define ALL_FIELDS                                                                                 \
    (PCMON_MI_MEM_TOTAL | PCMON_MI_MEM_FREE | PCMON_MI_MEM_AVAILABLE | PCMON_MI_SWAP_TOTAL |       \
     PCMON_MI_SWAP_FREE | PCMON_MI_SWAP_CACHED)

// A meminfo the way a 6.x kernel writes it, with the lines around the ones pcmon reads.
static const char kMeminfo[] = "MemTotal:       32575916 kB\n"
                               "MemFree:         1000000 kB\n"
                               "MemAvailable:   20000000 kB\n"
                               "Buffers:          512000 kB\n"
                               "Cached:         12000000 kB\n"
                               "SwapCached:        51200 kB\n"
                               "Active:          8000000 kB\n"
                               "SwapTotal:       8388604 kB\n"
                               "SwapFree:        7340028 kB\n"
                               "Zswap:                0 kB\n"
                               "Zswapped:             0 kB\n"
                               "Dirty:              1234 kB\n"
                               "HugePages_Total:       0\n";

static void test_meminfo_swap_fields(void) {
    PcmonMeminfo m = pcmon_meminfo_parse(kMeminfo);
    g_assert_cmpuint(m.have, ==, ALL_FIELDS);
    g_assert_cmpuint(m.mem_total, ==, 32575916 * KIB);
    g_assert_cmpuint(m.mem_available, ==, 20000000 * KIB);
    g_assert_cmpuint(m.swap_total, ==, 8388604 * KIB);
    g_assert_cmpuint(m.swap_free, ==, 7340028 * KIB);
    g_assert_cmpuint(m.swap_cached, ==, 51200 * KIB);

    PcmonRam r = pcmon_parse_meminfo(kMeminfo);
    g_assert_true(r.present);
    g_assert_true(r.available.set && r.available.value == 20000000.0 * KIB);
    g_assert_true(r.swap_total.set && r.swap_total.value == 8388604.0 * KIB);
    g_assert_true(r.swap_free.set && r.swap_free.value == 7340028.0 * KIB);
    g_assert_true(r.swap_cached.set && r.swap_cached.value == 51200.0 * KIB);
    g_assert_false(r.swappiness.set); // not in meminfo
    PcmonOpt used = pcmon_ram_swap_used(&r);
    g_assert_true(used.set && used.value == 1048576.0 * KIB);
}

static void test_meminfo_without_swap_lines(void) {
    PcmonMeminfo m = pcmon_meminfo_parse("MemTotal: 1000 kB\nMemAvailable: 400 kB\n");
    g_assert_cmpuint(m.have, ==, PCMON_MI_MEM_TOTAL | PCMON_MI_MEM_AVAILABLE);
    PcmonRam r = pcmon_parse_meminfo("MemTotal: 1000 kB\nMemAvailable: 400 kB\n");
    g_assert_true(r.present);
    g_assert_false(r.swap_total.set);
    g_assert_false(r.swap_free.set);
    g_assert_false(r.swap_cached.set);
    g_assert_false(pcmon_ram_swap_used(&r).set);
    g_assert_cmpint(pcmon_ram_swap_plan(&r).verdict, ==, PCMON_SWAP_UNKNOWN);
    // Without MemTotal nothing is set, swap lines or not.
    r = pcmon_parse_meminfo("SwapTotal: 100 kB\nSwapFree: 50 kB\n");
    g_assert_false(r.present);
    g_assert_false(r.swap_total.set);
}

static void test_meminfo_zero_swap(void) {
    const char *text = "MemTotal: 1000 kB\nMemAvailable: 400 kB\nSwapCached: 0 kB\n"
                       "SwapTotal: 0 kB\nSwapFree: 0 kB\n";
    PcmonRam r = pcmon_parse_meminfo(text);
    g_assert_true(r.swap_total.set && r.swap_total.value == 0.0);
    g_assert_true(r.swap_free.set && r.swap_free.value == 0.0);
    g_assert_true(r.swap_cached.set && r.swap_cached.value == 0.0);
    g_assert_cmpint(pcmon_ram_swap_plan(&r).verdict, ==, PCMON_SWAP_NO_SWAP);
}

static void test_meminfo_odd_lines(void) {
    // Near-miss keys, a missing number, a value that overflows in bytes, no space after ':'.
    PcmonMeminfo m = pcmon_meminfo_parse("SwapTotalX: 5 kB\nSwapFree: kB\n"
                                         "SwapTotal: 18014398509481984 kB\nSwapCached:12 kB\n"
                                         " MemTotal: 7 kB\nMemTotal 8 kB\n");
    g_assert_cmpuint(m.have, ==, PCMON_MI_SWAP_CACHED);
    g_assert_cmpuint(m.swap_cached, ==, 12 * KIB);
    // The largest number that still fits in bytes, and the last of two lines wins.
    m = pcmon_meminfo_parse("SwapTotal: 18014398509481983 kB\nSwapFree: 1 kB\nSwapFree: 2 kB");
    g_assert_cmpuint(m.swap_total, ==, 18014398509481983ULL * KIB);
    g_assert_cmpuint(m.swap_free, ==, 2 * KIB);
    g_assert_cmpuint(pcmon_meminfo_parse(NULL).have, ==, 0);
    g_assert_cmpuint(pcmon_meminfo_parse("").have, ==, 0);
}

// Every field set: RAM total and available, swap total, free and cached, all in bytes.
static PcmonMeminfo info(guint64 total, guint64 available, guint64 swap_total, guint64 swap_free,
                         guint64 swap_cached) {
    PcmonMeminfo m = {ALL_FIELDS, total, 0, available, swap_total, swap_free, swap_cached};
    return m;
}

static void test_reserve_floor_and_five_percent(void) {
    PcmonMeminfo m = info(8 * GIB, 4 * GIB, 2 * GIB, 1 * GIB, 0);
    g_assert_cmpuint(pcmon_swap_plan(&m).reserve, ==, 512 * MIB); // 5% would be 410 MiB
    m.mem_total = 10 * GIB;                                       // 5% is exactly 512 MiB
    g_assert_cmpuint(pcmon_swap_plan(&m).reserve, ==, 512 * MIB);
    m.mem_total = 10 * GIB + 20 * KIB;
    g_assert_cmpuint(pcmon_swap_plan(&m).reserve, ==, 512 * MIB + KIB);
    m.mem_total = 32 * GIB;
    g_assert_cmpuint(pcmon_swap_plan(&m).reserve, ==, 32 * GIB / 20);
}

static void test_need_at_the_limit(void) {
    // reserve 512 MiB, 4 GiB available: 3.5 GiB of need is the most that fits.
    PcmonMeminfo m = info(8 * GIB, 4 * GIB, 8 * GIB, 8 * GIB - 3584 * MIB - 100 * MIB, 100 * MIB);
    PcmonSwapPlan plan = pcmon_swap_plan(&m);
    g_assert_cmpuint(plan.need, ==, 3584 * MIB);
    g_assert_cmpuint(plan.need + plan.reserve, ==, plan.available);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_FITS);
    m.swap_free -= KIB; // one page more is too much
    plan = pcmon_swap_plan(&m);
    g_assert_cmpuint(plan.need, ==, 3584 * MIB + KIB);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_NO_ROOM);
    // With the 5% reserve (32 GiB of RAM: 1.6 GiB) the same way.
    m = info(32 * GIB, 6 * GIB, 8 * GIB, 0, 0);
    m.swap_free = m.swap_total - (6 * GIB - 32 * GIB / 20);
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_FITS);
    m.swap_free -= KIB;
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NO_ROOM);
}

static void test_nothing_to_move(void) {
    PcmonMeminfo m = info(8 * GIB, 4 * GIB, 2 * GIB, 2 * GIB, 0); // swap empty
    PcmonSwapPlan plan = pcmon_swap_plan(&m);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_NOTHING);
    g_assert_cmpuint(plan.need, ==, 0);
    m = info(8 * GIB, 4 * GIB, 2 * GIB, 1 * GIB, 1 * GIB); // all of it cached in RAM too
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NOTHING);
    m = info(8 * GIB, 0, 2 * GIB, 1 * GIB, 3 * GIB); // inconsistent: no wrap-around, no RAM
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NOTHING);
    m = info(8 * GIB, 4 * GIB, 2 * GIB, 3 * GIB, 0); // free above total: the same
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NOTHING);
}

static void test_no_swap_and_unknown(void) {
    PcmonMeminfo m = info(8 * GIB, 4 * GIB, 0, 0, 0);
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NO_SWAP);
    m.have = PCMON_MI_SWAP_TOTAL; // SwapTotal 0 alone is enough
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_NO_SWAP);
    static const unsigned kNeeded[] = {PCMON_MI_MEM_TOTAL, PCMON_MI_MEM_AVAILABLE,
                                       PCMON_MI_SWAP_TOTAL, PCMON_MI_SWAP_FREE,
                                       PCMON_MI_SWAP_CACHED};
    for (gsize i = 0; i < G_N_ELEMENTS(kNeeded); i++) {
        m = info(8 * GIB, 4 * GIB, 2 * GIB, 1 * GIB, 0);
        m.have &= ~kNeeded[i];
        g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_UNKNOWN);
    }
    m = info(8 * GIB, 4 * GIB, 2 * GIB, 1 * GIB, 0);
    m.have &= ~PCMON_MI_MEM_FREE; // not part of the rule
    g_assert_cmpint(pcmon_swap_plan(&m).verdict, ==, PCMON_SWAP_FITS);
}

static void test_available_below_reserve(void) {
    PcmonMeminfo m = info(8 * GIB, 100 * MIB, 2 * GIB, 2 * GIB - MIB, 0);
    PcmonSwapPlan plan = pcmon_swap_plan(&m);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_NO_ROOM);
    g_assert_cmpuint(plan.available, ==, 100 * MIB);
}

static char *describe(PcmonMeminfo m) {
    PcmonSwapPlan plan = pcmon_swap_plan(&m);
    char buf[160];
    pcmon_swap_plan_describe(&plan, buf, sizeof buf);
    return g_strdup(buf);
}

static void test_describe(void) {
    // The example from the spec: 32 GiB of RAM (1.6 GiB reserve), 6.1 GiB to move, 4.3 free.
    char *text = describe(info(32 * GIB, 4508877 * KIB, 8 * GIB, 8 * GIB - 6396314 * KIB, 0));
    g_assert_cmpstr(text, ==, "Needs 6.1 GiB free RAM (plus 1.6 GiB reserve); 4.3 GiB available");
    g_free(text);
    text = describe(info(8 * GIB, 600 * MIB, 8 * GIB, 7 * GIB, 0));
    g_assert_cmpstr(text, ==, "Needs 1.0 GiB free RAM (plus 512 MiB reserve); 600 MiB available");
    g_free(text);
    text = describe(info(8 * GIB, 4 * GIB, 8 * GIB, 8 * GIB - 974 * MIB, 0));
    g_assert_cmpstr(text, ==, "Moves 974 MiB from swap into RAM");
    g_free(text);
    text = describe(info(8 * GIB, 4 * GIB, 8 * GIB, 8 * GIB - 8 * KIB, 0));
    g_assert_cmpstr(text, ==, "Moves 8 KiB from swap into RAM");
    g_free(text);
    text = describe(info(8 * GIB, 4 * GIB, 8 * GIB, 8 * GIB, 0));
    g_assert_cmpstr(text, ==, "Nothing in swap");
    g_free(text);
    text = describe(info(8 * GIB, 4 * GIB, 0, 0, 0));
    g_assert_cmpstr(text, ==, "No swap is in use");
    g_free(text);
    PcmonMeminfo none = {0};
    text = describe(none);
    g_assert_cmpstr(text, ==, "Memory information is incomplete");
    g_free(text);
    // Cut to fit, always terminated.
    PcmonSwapPlan plan = pcmon_swap_plan(&none);
    char small[8];
    memset(small, 'x', sizeof small);
    pcmon_swap_plan_describe(&plan, small, sizeof small);
    g_assert_cmpstr(small, ==, "Memory ");
}

static void test_fixture_reading(void) {
    char *root = pcmon_fixture_make();
    char *proc = g_build_filename(root, "proc", NULL);
    PcmonRam r = pcmon_read_ram(proc);
    g_assert_true(r.swappiness.set && r.swappiness.value == 60.0);
    PcmonSwapPlan plan = pcmon_ram_swap_plan(&r);
    g_assert_cmpint(plan.verdict, ==, PCMON_SWAP_FITS);
    g_assert_cmpuint(plan.need, ==, (8388604 - 7340028 - 51200) * KIB);
    g_assert_cmpuint(plan.available, ==, 20000000 * KIB);
    g_assert_cmpuint(plan.reserve, ==, 32575916 * KIB / 20);
    // swappiness: missing, not a number, out of range, or with spaces around it.
    static const struct {
        const char *text;
        int value; // -1: unset
    } kCases[] = {{"abc\n", -1}, {"300\n", -1}, {"-1\n", -1}, {" 61\n", 61}, {"0", 0}};
    for (gsize i = 0; i < G_N_ELEMENTS(kCases); i++) {
        pcmon_fixture_write(root, "proc/sys/vm/swappiness", kCases[i].text);
        r = pcmon_read_ram(proc);
        g_assert_cmpint(r.swappiness.set ? (int)r.swappiness.value : -1, ==, kCases[i].value);
    }
    char *path = g_build_filename(proc, "sys", "vm", "swappiness", NULL);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_false(pcmon_read_ram(proc).swappiness.set);
    g_free(path);
    g_free(proc);
    pcmon_fixture_remove(root);
}

static void test_swaps_parse(void) {
    static const char kSwaps[] =
        "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n"
        "/dev/nvme0n1p3                          partition\t16777212\t1048576\t\t-2\n"
        "/swapfile                               file\t\t2097148\t\t0\t\t-3\n"
        "/dev/zram0                              partition\t8388604\t\t524288\t\t100\n"
        "/mnt/my\\040swap\\040file                 file\t\t1048572\t\t0\t\t0\n"
        "/odd\\134name\\011x                       file\t\t4\t\t0\t\t32767\n"
        "/lowest                                 file\t\t4\t\t0\t\t-32768";
    PcmonSwapArea areas[8];
    g_assert_cmpint(pcmon_swaps_parse(kSwaps, areas, G_N_ELEMENTS(areas)), ==, 6);
    g_assert_cmpstr(areas[0].path, ==, "/dev/nvme0n1p3");
    g_assert_cmpint(areas[0].priority, ==, -2);
    g_assert_cmpuint(areas[0].size_kib, ==, 16777212);
    g_assert_cmpuint(areas[0].used_kib, ==, 1048576);
    g_assert_cmpstr(areas[1].path, ==, "/swapfile");
    g_assert_cmpint(areas[1].priority, ==, -3);
    g_assert_cmpstr(areas[2].path, ==, "/dev/zram0");
    g_assert_cmpint(areas[2].priority, ==, 100);
    g_assert_cmpuint(areas[2].used_kib, ==, 524288);
    g_assert_cmpstr(areas[3].path, ==, "/mnt/my swap file");
    g_assert_cmpint(areas[3].priority, ==, 0);
    g_assert_cmpstr(areas[4].path, ==, "/odd\\name\tx");
    g_assert_cmpint(areas[4].priority, ==, 32767);
    g_assert_cmpint(areas[5].priority, ==, -32768);
}

static void test_swaps_header_only(void) {
    PcmonSwapArea areas[2];
    const char *header = "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority";
    g_assert_cmpint(pcmon_swaps_parse(header, areas, 2), ==, 0);
    char *with_newline = g_strconcat(header, "\n", NULL);
    g_assert_cmpint(pcmon_swaps_parse(with_newline, areas, 2), ==, 0);
    g_free(with_newline);
    with_newline = g_strconcat(header, "\n\n  \n", NULL); // blank lines are skipped
    g_assert_cmpint(pcmon_swaps_parse(with_newline, areas, 2), ==, 0);
    g_free(with_newline);
}

static void test_swaps_malformed(void) {
    static const char *const kLines[] = {
        "/dev/sda2 partition 100 0",          // a field missing
        "/dev/sda2 partition 100 0 -2 extra", // one too many
        "/dev/sda2 partition 100 0 high",     "/dev/sda2 partition 100 0 32768",
        "/dev/sda2 partition 100 0 -32769",   "/dev/sda2 partition 100 0 -",
        "/dev/sda2 partition 100 0 +5",       "/dev/sda2 partition 1x 0 -2",
        "/dev/sda2 partition 100 -1 -2",      "dev/sda2 partition 100 0 -2", // not absolute
        "/a\\04x partition 100 0 -2",         "/a\\000b partition 100 0 -2", // NUL
        "/a\\400 partition 100 0 -2",         "/a\\ partition 100 0 -2",
        "/a\\x41 partition 100 0 -2",
    };
    PcmonSwapArea areas[2];
    for (gsize i = 0; i < G_N_ELEMENTS(kLines); i++) {
        char *text = g_strconcat("Filename Type Size Used Priority\n", kLines[i], "\n", NULL);
        g_assert_cmpint(pcmon_swaps_parse(text, areas, 2), ==, -1);
        g_free(text);
    }
    g_assert_cmpint(pcmon_swaps_parse(NULL, areas, 2), ==, -1);
    g_assert_cmpint(pcmon_swaps_parse("", areas, 2), ==, -1);
    g_assert_cmpint(pcmon_swaps_parse("/dev/sda2 partition 100 0 -2\n", areas, 2), ==, -1);
    // More areas than room for them.
    const char *two = "Filename\n/a file 4 0 -2\n/b file 4 0 -3\n";
    g_assert_cmpint(pcmon_swaps_parse(two, areas, 1), ==, -1);
    g_assert_cmpint(pcmon_swaps_parse(two, areas, 2), ==, 2);
    // A path one byte too long for PCMON_SWAP_PATH_MAX, and the longest that fits.
    GString *text = g_string_new("Filename\n/");
    for (int i = 1; i < PCMON_SWAP_PATH_MAX - 1; i++) {
        g_string_append_c(text, 'p');
    }
    g_string_append(text, " file 4 0 -2\n");
    g_assert_cmpint(pcmon_swaps_parse(text->str, areas, 2), ==, 1);
    g_assert_cmpuint(strlen(areas[0].path), ==, PCMON_SWAP_PATH_MAX - 1);
    g_string_insert_c(text, 10, 'p');
    g_assert_cmpint(pcmon_swaps_parse(text->str, areas, 2), ==, -1);
    g_string_free(text, TRUE);
}

static void test_swap_flags_and_order(void) {
    PcmonSwapArea area;
    memset(&area, 0, sizeof area);
    area.priority = 100;
    g_assert_cmpint(pcmon_swap_area_flags(&area), ==, SWAP_FLAG_PREFER | 100);
    area.priority = 0;
    g_assert_cmpint(pcmon_swap_area_flags(&area), ==, SWAP_FLAG_PREFER);
    area.priority = 32767;
    g_assert_cmpint(pcmon_swap_area_flags(&area), ==, SWAP_FLAG_PREFER | 32767);
    area.priority = -1;
    g_assert_cmpint(pcmon_swap_area_flags(&area), ==, 0);
    area.priority = -2;
    g_assert_cmpint(pcmon_swap_area_flags(&area), ==, 0);

    static const int kPriorities[] = {-2, 100, -3, 5, 100};
    PcmonSwapArea areas[G_N_ELEMENTS(kPriorities)];
    for (gsize i = 0; i < G_N_ELEMENTS(kPriorities); i++) {
        areas[i].priority = kPriorities[i];
    }
    int order[G_N_ELEMENTS(kPriorities)];
    pcmon_swaps_order(areas, G_N_ELEMENTS(areas), order);
    static const int kExpected[] = {1, 4, 3, 0, 2}; // highest first; equal ones keep their order
    for (gsize i = 0; i < G_N_ELEMENTS(kExpected); i++) {
        g_assert_cmpint(order[i], ==, kExpected[i]);
    }
    pcmon_swaps_order(areas, 0, order); // nothing to do
}

static void test_fixture_swaps(void) {
    char *root = pcmon_fixture_make();
    char *path = g_build_filename(root, "proc", "swaps", NULL);
    char *text = NULL;
    g_assert_true(g_file_get_contents(path, &text, NULL, NULL));
    PcmonSwapArea areas[4];
    g_assert_cmpint(pcmon_swaps_parse(text, areas, 4), ==, 2);
    g_assert_cmpstr(areas[0].path, ==, "/dev/zram0");
    g_assert_cmpint(areas[0].priority, ==, 100);
    g_assert_cmpstr(areas[1].path, ==, "/swap.img");
    g_assert_cmpint(areas[1].priority, ==, -2);
    g_assert_cmpuint(areas[0].size_kib + areas[1].size_kib, ==, 8388604); // SwapTotal
    g_free(text);
    g_free(path);
    pcmon_fixture_remove(root);
}

static void test_swappiness_values(void) {
    static const struct {
        const char *text;
        int value;
    } kGood[] = {{"0", 0}, {"60", 60}, {"200", 200}, {"7", 7}, {"060", 60}};
    for (gsize i = 0; i < G_N_ELEMENTS(kGood); i++) {
        int value = -1;
        g_assert_true(pcmon_swappiness_parse(kGood[i].text, &value));
        g_assert_cmpint(value, ==, kGood[i].value);
    }
    static const char *const kBad[] = {"-1",  "201",  "6 0", "+5", "",    "0x10", "1000",    " 60",
                                       "60 ", "60\n", "1e2", "6a", "999", "0060", "\xd9\xa6"};
    for (gsize i = 0; i < G_N_ELEMENTS(kBad); i++) {
        int value = 12345;
        g_assert_false(pcmon_swappiness_parse(kBad[i], &value));
        g_assert_cmpint(value, ==, 12345); // untouched
    }
    int value = 12345;
    g_assert_false(pcmon_swappiness_parse(NULL, &value));
}

static void test_persist_file_content(void) {
    char buf[256];
    int len = pcmon_swappiness_conf(60, buf, sizeof buf);
    g_assert_cmpstr(buf, ==,
                    "# Written by pcmon (Options, Swappiness, \"Keep after restart\").\n"
                    "# Delete this file to go back to the system's default.\n"
                    "vm.swappiness = 60\n");
    g_assert_cmpint(len, ==, (int)strlen(buf));
    g_assert_cmpint(pcmon_swappiness_conf(0, buf, sizeof buf), >, 0);
    g_assert_true(g_str_has_suffix(buf, "\nvm.swappiness = 0\n"));
    g_assert_cmpint(pcmon_swappiness_conf(200, buf, sizeof buf), >, 0);
    g_assert_true(g_str_has_suffix(buf, "\nvm.swappiness = 200\n"));
    g_assert_cmpint(pcmon_swappiness_conf(-1, buf, sizeof buf), ==, -1);
    g_assert_cmpint(pcmon_swappiness_conf(201, buf, sizeof buf), ==, -1);
    g_assert_cmpint(pcmon_swappiness_conf(60, buf, (size_t)len), ==, -1); // no room for the NUL
    g_assert_cmpint(pcmon_swappiness_conf(60, buf, (size_t)len + 1), ==, len);
    g_assert_cmpstr(PCMON_SWAPPINESS_CONF, ==, "/etc/sysctl.d/99-pcmon-swappiness.conf");
}

static void test_json_ram_fields(void) {
    char *root = pcmon_fixture_make();
    char *proc = g_build_filename(root, "proc", NULL);
    PcmonSnapshot *snap = pcmon_snapshot_new();
    snap->ram = pcmon_read_ram(proc);
    char *json = pcmon_snapshot_to_json(snap);
    g_assert_nonnull(strstr(json, "\"ram\": {\n    \"swap_total\": 8589930496,\n"
                                  "    \"swap_used\": 1073741824,\n"
                                  "    \"swap_cached\": 52428800,\n"
                                  "    \"swappiness\": 60,\n"
                                  "    \"available\": 20480000000,\n"
                                  "    \"used\": 12877737984,\n"
                                  "    \"total\": 33357737984\n  }"));
    g_free(json);
    // No swap lines, no MemAvailable, no swappiness file: null, not 0.
    pcmon_fixture_write(root, "proc/meminfo", "MemTotal: 1000 kB\nMemFree: 100 kB\n");
    char *path = g_build_filename(proc, "sys", "vm", "swappiness", NULL);
    g_unlink(path);
    snap->ram = pcmon_read_ram(proc);
    json = pcmon_snapshot_to_json(snap);
    g_assert_nonnull(strstr(json, "\"swap_total\": null,\n    \"swap_used\": null,\n"
                                  "    \"swap_cached\": null,\n    \"swappiness\": null,\n"
                                  "    \"available\": null,\n    \"used\": 921600,\n"));
    g_free(json);
    g_free(path);
    pcmon_snapshot_free(snap);
    g_free(proc);
    pcmon_fixture_remove(root);
}

int main(int argc, char **argv) {
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/swap/meminfo/swap_fields", test_meminfo_swap_fields);
    g_test_add_func("/swap/meminfo/no_swap_lines", test_meminfo_without_swap_lines);
    g_test_add_func("/swap/meminfo/zero_swap", test_meminfo_zero_swap);
    g_test_add_func("/swap/meminfo/odd_lines", test_meminfo_odd_lines);
    g_test_add_func("/swap/plan/reserve", test_reserve_floor_and_five_percent);
    g_test_add_func("/swap/plan/need_at_the_limit", test_need_at_the_limit);
    g_test_add_func("/swap/plan/nothing_to_move", test_nothing_to_move);
    g_test_add_func("/swap/plan/no_swap_and_unknown", test_no_swap_and_unknown);
    g_test_add_func("/swap/plan/available_below_reserve", test_available_below_reserve);
    g_test_add_func("/swap/plan/describe", test_describe);
    g_test_add_func("/swap/plan/fixture", test_fixture_reading);
    g_test_add_func("/swap/swaps/parse", test_swaps_parse);
    g_test_add_func("/swap/swaps/header_only", test_swaps_header_only);
    g_test_add_func("/swap/swaps/malformed", test_swaps_malformed);
    g_test_add_func("/swap/swaps/flags_and_order", test_swap_flags_and_order);
    g_test_add_func("/swap/swaps/fixture", test_fixture_swaps);
    g_test_add_func("/swap/swappiness/values", test_swappiness_values);
    g_test_add_func("/swap/swappiness/persist_file", test_persist_file_content);
    g_test_add_func("/swap/json", test_json_ram_fields);
    return g_test_run();
}
