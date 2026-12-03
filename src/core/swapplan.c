// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Parses /proc/meminfo and /proc/swaps and applies the swap rules; also built into the helper.

#include "core/swapplan.h"

#include <stdio.h>
#include <string.h>
#include <sys/swap.h>

#define KIB 1024ULL
#define MIB (1024ULL * KIB)
#define GIB (1024ULL * MIB)

static bool is_digit(char c) {
    return c >= '0' && c <= '9';
}

static bool is_blank(char c) {
    return c == ' ' || c == '\t';
}

// Reads the decimal number at *p, moving *p past it. FALSE, with *p unchanged, when there is no
// digit or the number is larger than max.
static bool parse_u64(const char **p, uint64_t max, uint64_t *out) {
    const char *s = *p;
    if (!is_digit(*s)) {
        return false;
    }
    uint64_t value = 0;
    for (; is_digit(*s); s++) {
        unsigned digit = (unsigned)(*s - '0');
        if (value > (max - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *p = s;
    *out = value;
    return true;
}

PcmonMeminfo pcmon_meminfo_parse(const char *text) {
    PcmonMeminfo info = {0};
    if (text == NULL) {
        return info;
    }
    const struct {
        const char *key;
        unsigned bit;
        uint64_t *field;
    } keys[] = {
        {"MemTotal", PCMON_MI_MEM_TOTAL, &info.mem_total},
        {"MemFree", PCMON_MI_MEM_FREE, &info.mem_free},
        {"MemAvailable", PCMON_MI_MEM_AVAILABLE, &info.mem_available},
        {"SwapTotal", PCMON_MI_SWAP_TOTAL, &info.swap_total},
        {"SwapFree", PCMON_MI_SWAP_FREE, &info.swap_free},
        {"SwapCached", PCMON_MI_SWAP_CACHED, &info.swap_cached},
    };
    for (const char *line = text; *line != '\0';) {
        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            size_t len = strlen(keys[i].key);
            if (strncmp(line, keys[i].key, len) != 0 || line[len] != ':') {
                continue;
            }
            const char *p = line + len + 1;
            while (is_blank(*p)) {
                p++;
            }
            uint64_t kib;
            if (parse_u64(&p, UINT64_MAX / KIB, &kib)) {
                *keys[i].field = kib * KIB;
                info.have |= keys[i].bit;
            }
            break;
        }
        const char *end = strchr(line, '\n');
        if (end == NULL) {
            break;
        }
        line = end + 1;
    }
    return info;
}

static uint64_t minus(uint64_t a, uint64_t b) {
    return a > b ? a - b : 0;
}

PcmonSwapPlan pcmon_swap_plan(const PcmonMeminfo *info) {
    PcmonSwapPlan plan = {PCMON_SWAP_UNKNOWN, 0, 0, 0};
    if ((info->have & PCMON_MI_SWAP_TOTAL) && info->swap_total == 0) {
        plan.verdict = PCMON_SWAP_NO_SWAP;
        return plan;
    }
    const unsigned needed = PCMON_MI_MEM_TOTAL | PCMON_MI_MEM_AVAILABLE | PCMON_MI_SWAP_TOTAL |
                            PCMON_MI_SWAP_FREE | PCMON_MI_SWAP_CACHED;
    if ((info->have & needed) != needed) {
        return plan;
    }
    plan.need = minus(minus(info->swap_total, info->swap_free), info->swap_cached);
    uint64_t five_percent = info->mem_total / 20;
    plan.reserve = five_percent > PCMON_SWAP_RESERVE_MIN ? five_percent : PCMON_SWAP_RESERVE_MIN;
    plan.available = info->mem_available;
    if (plan.need == 0) {
        plan.verdict = PCMON_SWAP_NOTHING;
    } else if (plan.reserve <= plan.available && plan.need <= plan.available - plan.reserve) {
        plan.verdict =
            PCMON_SWAP_FITS; // need + reserve <= available, written so it cannot overflow
    } else {
        plan.verdict = PCMON_SWAP_NO_ROOM;
    }
    return plan;
}

// "6.1 GiB", "512 MiB" or "12 KiB".
static void format_size(uint64_t bytes, char *buf, size_t size) {
    if (bytes >= GIB) {
        snprintf(buf, size, "%.1f GiB", (double)bytes / (double)GIB);
    } else if (bytes >= MIB) {
        snprintf(buf, size, "%.0f MiB", (double)bytes / (double)MIB);
    } else {
        snprintf(buf, size, "%llu KiB", (unsigned long long)(bytes / KIB));
    }
}

void pcmon_swap_plan_describe(const PcmonSwapPlan *plan, char *buf, size_t size) {
    char need[32], reserve[32], available[32];
    format_size(plan->need, need, sizeof need);
    format_size(plan->reserve, reserve, sizeof reserve);
    format_size(plan->available, available, sizeof available);
    switch (plan->verdict) {
    case PCMON_SWAP_FITS:
        snprintf(buf, size, "Moves %s from swap into RAM", need);
        break;
    case PCMON_SWAP_NO_SWAP:
        snprintf(buf, size, "No swap is in use");
        break;
    case PCMON_SWAP_NOTHING:
        snprintf(buf, size, "Nothing in swap");
        break;
    case PCMON_SWAP_NO_ROOM:
        snprintf(buf, size, "Needs %s free RAM (plus %s reserve); %s available", need, reserve,
                 available);
        break;
    default:
        snprintf(buf, size, "Memory information is incomplete");
        break;
    }
}

// Moves *p to the start of the next field on the line and returns its end; NULL when the line
// has no more fields.
static const char *next_field(const char **p) {
    while (is_blank(**p)) {
        (*p)++;
    }
    const char *end = *p;
    while (*end != '\0' && *end != '\n' && !is_blank(*end)) {
        end++;
    }
    return end != *p ? end : NULL;
}

static bool is_octal(char c) {
    return c >= '0' && c <= '7';
}

// Copies the field [s, end) into out, turning the kernel's \ooo escapes back into bytes.
// FALSE for any other backslash, an escaped NUL, or a path that does not fit.
static bool unescape_path(const char *s, const char *end, char *out, size_t size) {
    size_t n = 0;
    while (s < end) {
        unsigned char c = (unsigned char)*s++;
        if (c == '\\') {
            if (end - s < 3 || !is_octal(s[0]) || !is_octal(s[1]) || !is_octal(s[2])) {
                return false;
            }
            unsigned value =
                (unsigned)(s[0] - '0') * 64 + (unsigned)(s[1] - '0') * 8 + (unsigned)(s[2] - '0');
            if (value == 0 || value > 255) {
                return false;
            }
            c = (unsigned char)value;
            s += 3;
        }
        if (n + 1 >= size) {
            return false;
        }
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return true;
}

// A whole field holding a number up to max.
static bool parse_number_field(const char *s, const char *end, uint64_t max, uint64_t *out) {
    return parse_u64(&s, max, out) && s == end;
}

// A whole field holding a priority, -32768 to 32767 (the kernel keeps it in a short).
static bool parse_priority(const char *s, const char *end, int *out) {
    bool negative = *s == '-';
    uint64_t value;
    if (!parse_number_field(negative ? s + 1 : s, end, negative ? 32768 : 32767, &value)) {
        return false;
    }
    *out = negative ? -(int)value : (int)value;
    return true;
}

// One line of /proc/swaps: path, type, size, used, priority. FALSE when it is malformed.
static bool parse_area(const char *line, PcmonSwapArea *area) {
    const char *p = line;
    const char *starts[5], *ends[5];
    for (int i = 0; i < 5; i++) {
        ends[i] = next_field(&p);
        if (ends[i] == NULL) {
            return false;
        }
        starts[i] = p;
        p = ends[i];
    }
    return next_field(&p) == NULL && *starts[0] == '/' &&
           unescape_path(starts[0], ends[0], area->path, sizeof area->path) &&
           parse_number_field(starts[2], ends[2], UINT64_MAX, &area->size_kib) &&
           parse_number_field(starts[3], ends[3], UINT64_MAX, &area->used_kib) &&
           parse_priority(starts[4], ends[4], &area->priority);
}

int pcmon_swaps_parse(const char *text, PcmonSwapArea *areas, int max) {
    if (text == NULL || strncmp(text, "Filename", 8) != 0) {
        return -1;
    }
    int count = 0;
    const char *line = strchr(text, '\n'); // the end of the header
    while (line != NULL && *++line != '\0') {
        const char *p = line;
        if (next_field(&p) != NULL) { // not a blank line
            if (count == max || !parse_area(line, &areas[count])) {
                return -1;
            }
            count++;
        }
        line = strchr(line, '\n'); // a path cannot hold one: the kernel writes it as \012
    }
    return count;
}

int pcmon_swap_area_flags(const PcmonSwapArea *area) {
    if (area->priority < 0) {
        return 0;
    }
    return SWAP_FLAG_PREFER | ((area->priority << SWAP_FLAG_PRIO_SHIFT) & SWAP_FLAG_PRIO_MASK);
}

void pcmon_swaps_order(const PcmonSwapArea *areas, int count, int *order) {
    for (int i = 0; i < count; i++) {
        int j = i;
        for (; j > 0 && areas[order[j - 1]].priority < areas[i].priority; j--) {
            order[j] = order[j - 1];
        }
        order[j] = i;
    }
}

bool pcmon_swappiness_parse(const char *text, int *value) {
    if (text == NULL || text[0] == '\0') {
        return false;
    }
    int v = 0;
    for (size_t i = 0; text[i] != '\0'; i++) {
        if (i == 3 || !is_digit(text[i])) {
            return false;
        }
        v = v * 10 + (text[i] - '0');
    }
    if (v > PCMON_SWAPPINESS_MAX) {
        return false;
    }
    *value = v;
    return true;
}

int pcmon_swappiness_conf(int value, char *buf, size_t size) {
    if (value < 0 || value > PCMON_SWAPPINESS_MAX) {
        return -1;
    }
    int n = snprintf(buf, size,
                     "# Written by pcmon (Options, Swappiness, \"Keep after restart\").\n"
                     "# Delete this file to go back to the system's default.\n"
                     "vm.swappiness = %d\n",
                     value);
    return n < 0 || (size_t)n >= size ? -1 : n;
}
