// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The helper's "swappiness" command: sets vm.swappiness and writes or removes the persist file.

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/swapplan.h"
#include "helper/helper.h"

#define SWAPPINESS_PATH "/proc/sys/vm/swappiness"

static bool write_all(int fd, const char *data, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            if (n == 0) {
                errno = EIO;
            }
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}

static int write_value(int value) {
    char text[8];
    int len = snprintf(text, sizeof text, "%d\n", value);
    int fd = open(SWAPPINESS_PATH, O_WRONLY | O_CLOEXEC);
    bool ok = fd >= 0 && write_all(fd, text, (size_t)len);
    int err = errno;
    if (fd >= 0 && close(fd) != 0 && ok) {
        ok = false;
        err = errno;
    }
    if (ok) {
        return EXIT_OK;
    }
    if (err == EINVAL) {
        say("the kernel refused swappiness %d (kernels before 5.8 accept only 0 to 100)", value);
    } else {
        say("cannot write %s: %s", SWAPPINESS_PATH, strerror(err));
    }
    return EXIT_FAILED;
}

// Makes a rename or unlink in dir last through a crash. Failing here is not worth an error.
static void sync_dir(const char *dir) {
    int fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
}

// Replaces PCMON_SWAPPINESS_CONF in one step: a new file in the same folder, synced, then renamed
// over the old one, so a crash leaves either the old file or the new one.
static int write_conf(int value) {
    char text[256];
    int len = pcmon_swappiness_conf(value, text, sizeof text);
    char tmp[sizeof PCMON_SWAPPINESS_CONF + 32];
    // Hidden and not ending in .conf, so sysctl never reads it. Only root writes in this folder,
    // so a file with this process's id can only be left over from a crash: remove it.
    snprintf(tmp, sizeof tmp, "%s/.%s.%ld", PCMON_SWAPPINESS_CONF_DIR, PCMON_SWAPPINESS_CONF_NAME,
             (long)getpid());
    unlink(tmp);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    bool ok = len > 0 && fd >= 0 && fchmod(fd, 0644) == 0 && // 0644 whatever the umask
              write_all(fd, text, (size_t)len) && fsync(fd) == 0;
    int err = len > 0 ? errno : EINVAL;
    if (fd >= 0 && close(fd) != 0 && ok) {
        ok = false;
        err = errno;
    }
    if (ok && rename(tmp, PCMON_SWAPPINESS_CONF) != 0) {
        ok = false;
        err = errno;
    }
    if (!ok) {
        if (fd >= 0) {
            unlink(tmp);
        }
        say("swappiness is %d now, but %s could not be written: %s", value, PCMON_SWAPPINESS_CONF,
            strerror(err));
        return EXIT_FAILED;
    }
    sync_dir(PCMON_SWAPPINESS_CONF_DIR);
    return EXIT_OK;
}

static int remove_conf(int value) {
    if (unlink(PCMON_SWAPPINESS_CONF) != 0 && errno != ENOENT) {
        say("swappiness is %d now, but %s could not be removed: %s", value, PCMON_SWAPPINESS_CONF,
            strerror(errno));
        return EXIT_FAILED;
    }
    sync_dir(PCMON_SWAPPINESS_CONF_DIR);
    return EXIT_OK;
}

int set_swappiness(int value, Persist persist) {
    int status = write_value(value);
    if (status != EXIT_OK || persist == PERSIST_LEAVE) {
        return status; // a value the kernel refused is not persisted either
    }
    return persist == PERSIST_WRITE ? write_conf(value) : remove_conf(value);
}
