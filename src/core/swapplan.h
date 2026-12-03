// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Swap rules shared by pcmon and its root helper, in plain C (libc only, no GLib).

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// "Keep after restart" stores the swappiness here; pcmon-swap-helper writes and removes it.
#define PCMON_SWAPPINESS_CONF_DIR "/etc/sysctl.d"
#define PCMON_SWAPPINESS_CONF_NAME "99-pcmon-swappiness.conf"
#define PCMON_SWAPPINESS_CONF PCMON_SWAPPINESS_CONF_DIR "/" PCMON_SWAPPINESS_CONF_NAME

// The highest vm.swappiness (Linux 5.8 and newer; older kernels stop at 100).
#define PCMON_SWAPPINESS_MAX 200

// RAM that must stay available after a move: 5% of MemTotal, but at least this many bytes.
#define PCMON_SWAP_RESERVE_MIN (512ULL * 1024 * 1024)

// Bits of PcmonMeminfo.have, one per field found in the text.
enum {
    PCMON_MI_MEM_TOTAL = 1u << 0,
    PCMON_MI_MEM_FREE = 1u << 1,
    PCMON_MI_MEM_AVAILABLE = 1u << 2,
    PCMON_MI_SWAP_TOTAL = 1u << 3,
    PCMON_MI_SWAP_FREE = 1u << 4,
    PCMON_MI_SWAP_CACHED = 1u << 5,
};

// The /proc/meminfo fields pcmon uses, in bytes. A field counts only when its bit is in have.
typedef struct {
    unsigned have;
    uint64_t mem_total;
    uint64_t mem_free;
    uint64_t mem_available;
    uint64_t swap_total;
    uint64_t swap_free;
    uint64_t swap_cached;
} PcmonMeminfo;

// Parses /proc/meminfo text; NULL gives an empty result. A line counts only when it starts with
// the exact key and a colon ("SwapTotal:", not "SwapTotalX:") followed by a number of kB. A
// number too large to hold in bytes leaves the field unset. A repeated key: the last one wins.
PcmonMeminfo pcmon_meminfo_parse(const char *text);

typedef enum {
    PCMON_SWAP_FITS,    // something to move, and it fits
    PCMON_SWAP_NO_SWAP, // SwapTotal is 0
    PCMON_SWAP_NOTHING, // swap holds nothing that RAM does not hold too
    PCMON_SWAP_NO_ROOM, // need + reserve is more than MemAvailable
    PCMON_SWAP_UNKNOWN, // a field the rule needs is missing
} PcmonSwapVerdict;

typedef struct {
    PcmonSwapVerdict verdict;
    uint64_t need;      // SwapTotal - SwapFree - SwapCached: bytes in swap with no copy in RAM
    uint64_t reserve;   // max(PCMON_SWAP_RESERVE_MIN, 5% of MemTotal)
    uint64_t available; // MemAvailable
} PcmonSwapPlan;

// The rule for "Move swap to RAM", used by the window and again by the helper: it fits only
// when need > 0 and need + reserve <= MemAvailable. Needs MemTotal, MemAvailable, SwapTotal,
// SwapFree and SwapCached (SwapTotal 0 alone is enough to say there is no swap).
PcmonSwapPlan pcmon_swap_plan(const PcmonMeminfo *info);

// One line for the user, such as "Nothing in swap" or "Needs 6.1 GiB free RAM (plus 1.6 GiB
// reserve); 4.3 GiB available". The text is cut to fit; buf is always terminated (size > 0).
void pcmon_swap_plan_describe(const PcmonSwapPlan *plan, char *buf, size_t size);

// Most areas the kernel can have (MAX_SWAPFILES is 32 at most) and the longest path kept.
#define PCMON_SWAP_AREAS_MAX 32
#define PCMON_SWAP_PATH_MAX 4096

// One active swap area, as /proc/swaps lists it.
typedef struct {
    char path[PCMON_SWAP_PATH_MAX]; // with the kernel's octal escapes (\040 for a space) undone
    int priority;
    uint64_t size_kib;
    uint64_t used_kib;
} PcmonSwapArea;

// Parses /proc/swaps into areas. Returns the number of areas (0 for the header alone), or -1
// when the text is not what the kernel writes (no header, a field missing or extra, a bad
// number or escape, a path that is not absolute or too long) or lists more than max areas.
int pcmon_swaps_parse(const char *text, PcmonSwapArea *areas, int max);

// The swapon(2) flags that bring area back with its priority: SWAP_FLAG_PREFER and the
// priority when it is 0 or more. A negative priority was chosen by the kernel, so it gets 0
// and the kernel picks one again.
int pcmon_swap_area_flags(const PcmonSwapArea *area);

// Fills order[0..count) with the indexes of areas from the highest priority to the lowest
// (equal ones keep their order). Turned off and on in this order, areas with negative
// priorities get their old priorities back, because the kernel hands those out downwards.
void pcmon_swaps_order(const PcmonSwapArea *areas, int count, int *order);

// TRUE when text is a plain decimal number from 0 to PCMON_SWAPPINESS_MAX: 1 to 3 digits and
// nothing else (no sign, space or prefix). Sets *value only then.
bool pcmon_swappiness_parse(const char *text, int *value);

// Writes the text of PCMON_SWAPPINESS_CONF for value into buf. Returns its length, or -1 when
// value is out of range or buf is too small.
int pcmon_swappiness_conf(int value, char *buf, size_t size);

#ifdef __cplusplus
}
#endif
