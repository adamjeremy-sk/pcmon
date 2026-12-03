// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Captures: the files pcmon reads on one machine as one text file, and back into a folder.

#pragma once

#include <glib.h>

G_BEGIN_DECLS

// A capture holds the sysfs and procfs files that pcmon's readers look at on one machine, as
// plain text that can be sent by mail, reviewed in a diff and checked in as a test machine
// (tests/machines/). Format version 1, one record per line:
//
//   pcmon-capture 1          the first line, exactly
//   # TEXT                   a comment; blank lines are ignored too
//   file PATH                a regular file. Its content follows as "|" lines, each one "|" and
//   |LINE                    one line of the file without its newline; no "|" line at all is an
//   \ no newline at end      empty file. A line starting with "\" right after the last "|" line
//                            means that the file does not end with a newline.
//   link PATH TARGET         a symbolic link
//   dir PATH                 an empty folder that a link points to
//   unreadable PATH REASON   a file that exists but failed to read; REASON is the error, such as
//                            EIO, ENODATA or EACCES. It is loaded as an empty folder of that name:
//                            reading it fails for every user, root included, and folder listings
//                            still show it, so pcmon sees what it saw on the machine.
//   extra NAME               what a helper program printed, its content as for file: "lspci:SLOT"
//                            is `lspci -mm -s SLOT` for each GPU, "nvidia-smi" is the query pcmon
//                            makes (PCMON_SMI_QUERY). They are written only for captures of "/";
//                            loading puts them in DIR/extra/NAME, where pcmon itself does not look.
//
// PATH is relative to the captured root, starts with sys/ or proc/ and has no empty, "." or ".."
// part. It is always the real path, never one through a link: links are records of their own.
// TARGET is relative, zero or more ".." then names, and cannot leave the tree. In PATH, TARGET,
// REASON and NAME, bytes outside '!'..'~' and '\' itself are written as \xHH. Records may come in
// any order, but no path twice.
//
// Exactly these are captured, nothing else: in each /sys/class/hwmon/hwmon* folder (and each
// GPU's device/hwmon/hwmon*), name, temp*_input with their _label, _crit and _max, fan*_input
// with their _label, and the device link; for each /sys/class/drm/cardN (not the connectors) the
// link and, in its device folder, vendor, uevent, product_name, mem_info_vram_used,
// mem_info_vram_total and gpu_busy_percent; type and temp of each /sys/class/thermal/thermal_zone*;
// proc/meminfo, proc/swaps and proc/sys/vm/swappiness; proc/stat with only its "cpu " line and
// proc/cpuinfo with only its first "model name" line. Every link on the way to those is recorded
// at its real place, so the loaded tree resolves the same way (GPU fans are told from system fans
// by where the links lead).

#define PCMON_CAPTURE_ERROR (pcmon_capture_error_quark())
GQuark pcmon_capture_error_quark(void);

typedef enum {
    PCMON_CAPTURE_ERROR_FORMAT,    // the file is not a valid capture
    PCMON_CAPTURE_ERROR_NOT_EMPTY, // the folder to load into already holds something
} PcmonCaptureError;

// Writes a capture of the machine under root ("/", or a folder holding sys/ and proc/) to file,
// replacing it. lspci and nvidia-smi run only when root is "/", nvidia-smi only when an NVIDIA card
// is present. FALSE with error set when root is not a folder or file cannot be written.
gboolean pcmon_capture_write(const char *root, const char *file, GError **error);

// Makes the tree that the capture in file describes under dir, which is created when missing and
// must otherwise be empty. pcmon_sensors_new(dir) then reads what pcmon read on the captured
// machine. FALSE with error set when the capture is malformed (then nothing is written) or
// something cannot be made; nothing is ever written outside dir, and never through a link.
gboolean pcmon_capture_load(const char *file, const char *dir, GError **error);

G_END_DECLS
