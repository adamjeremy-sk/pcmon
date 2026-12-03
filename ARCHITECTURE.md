# Architecture

```
src/core/   sensor library, GLib only (no GTK)  -> libpcmon_core.a, pcmon-sensors
src/helper/ root helper, libc only              -> pcmon-swap-helper (built with the window)
src/ui/     GTK 4 window                        -> pcmon
data/       icon (pcmon.svg, pcmon.png 512 px), the .desktop entry, the polkit policy (.policy.in)
tests/      GLib g_test programs on a fake /sys + /proc tree; machines/ holds captures of other PCs;
            cxx_headers.cpp includes the core headers as C++17
tools/      install.sh, release.sh, bundle_install.sh, check_sources.sh, check_format.sh
.github/    workflows/ci.yml
```

## core

| File | Job |
|---|---|
| `types` | `PcmonSnapshot` and its parts (`PcmonCpu`, `PcmonGpu`, `PcmonTemp`, `PcmonFan`, `PcmonRam`), `PcmonOpt` (value or "not available") |
| `fsread` | read and parse small sysfs files; natural-ordered directory globs |
| `hwmon` | temperatures and fans of one hwmon directory |
| `cpu`, `ram` | `/proc/stat`, `/proc/cpuinfo`, `/proc/meminfo` (RAM and swap), `vm.swappiness`, CPU package temperature |
| `swapplan` | plain C, no GLib, also compiled into the helper: `/proc/meminfo` and `/proc/swaps` parsing, the "Move swap to RAM" rule and its wording, swappiness checks, the persist file's text |
| `gpu`, `nvidia`, `proc_run` | every GPU from `/sys/class/drm`; `lspci` and `nvidia-smi` helpers with a timeout |
| `sensors` | `pcmon_sensors_collect()` builds one `PcmonSnapshot`; the only entry point the UI needs |
| `json` | snapshot as JSON (used by `pcmon-sensors` and the tests) |
| `capture` | `pcmon-sensors --capture`: the files pcmon reads, as one text file; `--load` makes a folder of it again (see "Captures"). `capture_tree` follows links and reads files, `capture_text` is the text format, `capture_load` makes the folder |
| `settings`, `format` | settings file; display names and number formatting |

Everything takes a root path (`/` in production), so tests build a fake machine in a temp folder. External helpers (`lspci`, `nvidia-smi`) only run when the root is `/`, and `nvidia-smi` only when an NVIDIA card is present.

Every system fan has a stable id, `<chip>/fan<N>` (hwmon chip name and `fanN_input` number), or `<chip>@<device>/fan<N>` when two chips share a name. It is the fan's key in the `[fans]` group of `settings.ini` and its `"id"` in the `pcmon-sensors` JSON. There are no built-in fan names.

## Captures

The tests can only prove that pcmon works on the machines they describe. A capture turns any machine into one: `pcmon-sensors --capture FILE [ROOT]` writes the files pcmon's readers look at, and nothing else, into one plain-text file that a tester can mail and that can be checked in under `tests/machines/`. `pcmon-sensors --load FILE DIR` (or `pcmon_fixture_load` in the tests) makes the folder again, and `pcmon-sensors DIR` then reads what pcmon read on that machine.

What is captured: in each `/sys/class/hwmon/hwmon*` (and each GPU's `device/hwmon/hwmon*`) `name`, `temp*_input` with `_label`, `_crit`, `_max`, `fan*_input` with `_label`, and the `device` link; each `/sys/class/drm/cardN` link (not the connectors) and, in its `device/`, `vendor`, `uevent`, `product_name`, `mem_info_vram_used`, `mem_info_vram_total`, `gpu_busy_percent`; `type` and `temp` of each `/sys/class/thermal/thermal_zone*`; `/proc/meminfo`, `/proc/swaps`, `/proc/sys/vm/swappiness`, and `/proc/stat` and `/proc/cpuinfo` cut down to their `cpu ` and first `model name` lines. Captures of `/` also hold, for each GPU, `lspci -mm -s SLOT` (when lspci is installed), and with an NVIDIA card the `nvidia-smi` query pcmon makes; loading writes those to `DIR/extra/`, where pcmon does not look.

The format (version 1; `src/core/capture.h` has the full text) is line-oriented so it reads well in a diff:

```
pcmon-capture 1
# comment
link sys/class/hwmon/hwmon2 ../../devices/pci0000:00/0000:03:00.0/hwmon/hwmon2
file sys/devices/pci0000:00/0000:03:00.0/hwmon/hwmon2/name
|amdgpu
link sys/devices/pci0000:00/0000:03:00.0/hwmon/hwmon2/device ../../../0000:03:00.0
file sys/devices/pci0000:00/0000:03:00.0/product_name
|AMD Radeon RX 7900 XTX
\ no newline at end
unreadable sys/devices/platform/nct6775.2592/hwmon/hwmon2/fan2_input EIO
extra nvidia-smi
|00000000:01:00.0, NVIDIA GeForce RTX 3070, 47, 812, 8192, 30, 4
```

- A file's content follows as `|` lines, each one line of the file; a `\` line after them means the file has no newline at its end. Contents of any bytes come back exactly, empty files and embedded newlines included.
- Paths are relative to the captured root, start with `sys/` or `proc/` and are always real paths. Each link pcmon follows (`hwmonN`, its `device`, `cardN`, its `device`) is a record of its own at its real place, with the kernel's target text when that is in the safe form (`..` parts, then names) and the shortest such form otherwise, so the loaded tree resolves the same way: GPU fans are told from system fans, and `@device` fan ids are made, by where links lead. `dir` keeps a folder that a link points to when nothing captured lies inside it.
- A file that exists but fails to read (EIO, ENODATA, EACCES...) is an `unreadable` record. It is loaded as an empty folder of that name: reading it fails for every user, root included, and it still shows in listings, so pcmon sees the same readings and the same fan ids.
- Bytes outside `!`..`~`, and `\`, are written as `\xHH` in paths, targets and names.
- Loading checks the whole file first and writes nothing when it is malformed. It refuses absolute paths, `.`/`..` parts, link targets that are not `..` parts then names or that leave the folder, and paths listed twice; it writes only into an empty folder, opens every folder on the way with `O_NOFOLLOW`, and creates files with `O_EXCL`, so a capture cannot write outside the folder or through a link.

`tests/test_capture.c` checks the round trips (the fixture, odd contents, every file in `tests/machines/`) and the refused captures; `tests/test_machines.c` checks what pcmon finds on each machine in `tests/machines/`. The machines there now are synthetic (they say so at their top): a Ryzen desktop, a laptop with labelled fans, and a desktop with two fan chips of the same name plus a USB fan controller.

## ui

`main` parses options and starts the `GtkApplication`. `window` owns the settings and sections and redraws on every snapshot. `gpus` draws one section per GPU, `memory` the Memory section (RAM, swap, "Move swap to RAM"). `poller` runs `pcmon_sensors_collect` on a worker thread and hands each snapshot to the main thread with `g_idle_add`. `options` is the popover; `swappiness` its swappiness controls. `privileged` runs the root helper. `section`/`row`/`label`/`style` are small widget helpers. `keep_above` sends the X11 request.

Thread rules: only the poller thread touches `PcmonSensors`; only the main thread touches widgets. A snapshot is owned by whoever holds it. After `pcmon_poller_stop` the callback is never called again. A helper's result also arrives on the main thread (GSubprocess, async).

## Privilege model

pcmon always runs as the user. Moving swap into RAM and changing `vm.swappiness` need root, so they go through `pcmon-swap-helper`, started as `pkexec --disable-internal-agent HELPER ARGS` (`src/ui/privileged.c`):

- **The helper** (`src/helper/`: `pcmon-swap-helper.c` checks the arguments and moves swap, `set_swappiness.c` sets swappiness) is plain C and links only libc, so the code that runs as root is small and has no GLib or `pcmon_core` in it. It accepts exactly `move-to-ram` and `swappiness N [--persist|--no-persist]`; it checks every argument before doing anything, then refuses to go on unless it runs as root. It reads nothing from the environment (fixed paths, no locale), opens `/dev/null` on closed standard descriptors, and ignores SIGHUP, SIGINT, SIGQUIT, SIGTERM and SIGPIPE, so nothing short of SIGKILL stops it between turning a swap area off and on again, not even pcmon quitting. Exit status: 0 done, 2 usage, 3 not root, 4 does not fit or nothing to move, 5 failed. Messages are one line each on stderr; pcmon shows them without the `pcmon-swap-helper: ` prefix.
- **move-to-ram** reads `/proc/meminfo` again and applies the same rule as the window (`pcmon_swap_plan` in `swapplan.c`), then reads `/proc/swaps` (paths unescaped from `\ooo`) and calls `swapoff(2)` then `swapon(2)` on one area at a time, highest priority first. A priority of 0 or more is restored with `SWAP_FLAG_PREFER`; negative ones were handed out by the kernel, which hands them out again in the same order when the areas come back in that order. Before each further area it checks the rule again and stops if memory filled up. If `swapoff` fails it stops, checks `/proc/swaps` that the area is still on (and turns it on if not); an area that cannot be turned back on is reported with `WARNING`.
- **swappiness** writes `/proc/sys/vm/swappiness` first; only when the kernel took the value does `--persist` replace `/etc/sysctl.d/99-pcmon-swappiness.conf` (a new `O_EXCL` file in the same folder, mode 0644, `fsync`, `rename`, then `fsync` of the folder) or `--no-persist` delete it.
- **Finding the helper.** `pcmon_privileged_new` uses `<folder of /proc/self/exe>/../libexec/pcmon/pcmon-swap-helper` (where `install()` puts it: `${CMAKE_INSTALL_LIBEXECDIR}/pcmon`), resolved with `realpath()` because pkexec matches the policy by the exact path. Only when pcmon itself runs from its build tree (`PCMON_BUILD_DIR`) does it fall back to the helper in that tree (`PCMON_HELPER_BUILD_PATH`): an installed pcmon never runs a file at the path it was once built in (`tools/install.sh` run as root builds in a temporary folder that anyone could later recreate).
- **polkit.** `data/io.github.adamjeremy_sk.Pcmon.policy.in` becomes the policy with one action, `io.github.adamjeremy_sk.Pcmon.manage-swap` (`auth_admin_keep` for the active session), whose `org.freedesktop.policykit.exec.path` is the installed helper (`configure_file`; `tools/bundle_install.sh` rewrites it for the prefix it installs to). polkit reads only `/usr/share/polkit-1/actions`; under any other prefix pkexec falls back to its generic action, which works but asks every time. A helper under a user-writable prefix (`~/.local`) can be replaced by anything running as that user, so the password prompt is the only gate there, as with `sudo` on a script in your home folder.
- **Outcome.** pkexec exits 126 when the dialog is dismissed ("Cancelled") and 127 when authorization fails or no polkit agent runs ("No password prompt is available (no polkit agent running)"); other failures show the helper's message. `--disable-internal-agent` keeps pkexec from asking for the password in the terminal pcmon may have been started from.
- **Window lifetime.** The window owns one `GCancellable`, cancelled first thing in its destroy handler. The GSubprocess call holds a reference to it and checks it before calling back, so a result never reaches freed memory; cancelling never stops the helper.

The window's "Move swap to RAM" state and the helper decide with the same function, but the helper decides last: memory can fill up between the reading the button showed and the click.

With `--root DIR` (a fake tree, for testing) the window shows the fake readings, but the button and Apply still act on the real machine; the helper always reads the real `/proc`.

## Using src/core from another program

pcmon will be absorbed into a larger C++17 / GTK 4 / GtkSourceView 5 application (the host). Until then it is developed as its own program, and the host can already use `src/core`.

- **Linking.** The host pulls pcmon in with `add_subdirectory(path/to/pcmon pcmon)` and links `pcmon_core`, a static library that brings its include path (`src`, so `#include "core/sensors.h"`) and GLib. The CMake files only use `PROJECT_SOURCE_DIR` or paths relative to the current folder, never `CMAKE_SOURCE_DIR`, so pcmon can sit anywhere in the host's tree. As a subproject, pcmon adds no tests and no install rules (`PCMON_BUILD_TESTS`, `PCMON_INSTALL` default to OFF there); the host can also set `PCMON_BUILD_UI=OFF`.
- **C++.** The core headers can be included from C++ directly: their declarations sit inside `G_BEGIN_DECLS` / `G_END_DECLS` (a plain `extern "C"` block in `swapplan.h`, which has no GLib), with the `#include` lines outside. `tests/cxx_headers.cpp` compiles all of them as C++17 and links a few calls. Every name starts with `pcmon_`, `Pcmon` or `PCMON_`.
- **Threads.** A `PcmonSensors` keeps state between reads (the last CPU times, GPU names, the last `nvidia-smi` answer) and has no lock: use each one from one thread at a time. It may be made on one thread and used and freed on another, as pcmon's poller does, and separate `PcmonSensors` may run on separate threads. `pcmon_sensors_collect` blocks: it reads sysfs and procfs (a slow driver can take a while), the first call waits 0.25 s to measure CPU load, and it may run `lspci` and `nvidia-smi`. Call it off the UI thread and pass the snapshot over, as `src/ui/poller.c` does with `g_idle_add`. `pcmon_capture_write` and `pcmon_capture_load` block too. Functions that take no object (the parsers, `pcmon_swap_plan`, the format functions, `pcmon_snapshot_to_json`) use only their arguments and the files they read, so any thread may call them.
- **Ownership.** `pcmon_sensors_new` pairs with `pcmon_sensors_free`. `pcmon_sensors_collect` returns a new `PcmonSnapshot` that the caller frees with `pcmon_snapshot_free`; that frees everything in it too (the CPU name and temperature label, the `gpus` and `fans` arrays, every `PcmonGpu`, `PcmonFan` and `PcmonTemp` and their strings), so never free those on their own: `g_strdup` a string or `g_ptr_array_ref` an array to keep it longer. A snapshot holds nothing of the `PcmonSensors`, so it may move to another thread and outlive it. Any other `char *` result is a new string for `g_free` (`pcmon_snapshot_to_json`, `pcmon_settings_default_path`, `pcmon_format_fan`...); a `GPtrArray` or `GHashTable` result is the caller's and frees its elements when unreferenced; `const` results are borrowed. `swapplan.h` allocates nothing: results come back by value or in the caller's buffer.
- **No global state.** `src/core` has no mutable static or global variables (its only statics are constant tables), no locks, no signal handlers, and it never changes the locale, the environment or the working folder. What it shares process-wide belongs to GLib, which keeps it thread-safe: the quark of `PCMON_CAPTURE_ERROR` and `g_get_user_config_dir()`.
- **Child processes.** `pcmon_run_capture` starts a program (`g_spawn_async_with_pipes`, found in `PATH`, stderr to `/dev/null`), reads what it prints until the time limit, kills it with `SIGKILL` after that, and reaps it with `waitpid()` on its pid. `pcmon_sensors_collect` with root `/` uses it for `lspci -mm -s SLOT` (once per GPU without a `product_name`; the name is kept) and `nvidia-smi` (only while an NVIDIA card is present, at most every 2 s), each with a 2 s limit; `pcmon_capture_write` of `/` runs `lspci` once per GPU and `nvidia-smi` once with an NVIDIA card. A fake root runs neither. A host that reaps every child itself (`waitpid(-1)`, or `SIGCHLD` ignored) takes those exits away, and the reading is then missing.
- **Settings.** `PcmonSettings` has no lock: use it from one thread, normally the UI thread. `pcmon_settings_load` prints one line on stderr and copies the file to `<path>.bad` when it cannot read or parse it. `~/.config/pcmon/settings.ini` (`pcmon_settings_default_path()`) is shared with standalone pcmon, and `pcmon_settings_save` replaces the whole file with the copy in memory, so when both run, the last one to save wins and drops what the other changed since it loaded.

## Conventions

- Every `.c`, `.h`, `.cpp`, `.sh` starts with an SPDX line, the copyright line and a one-line purpose comment (`tools/check_sources.sh` enforces it).
- clang-format 18 (`.clang-format`); `tools/check_format.sh` checks it.
- pcmon is C; the one C++ file, `tests/cxx_headers.cpp`, is built only when CMake finds a C++ compiler.
- `-Wall -Wextra` always; `-Werror` only with `-DPCMON_WERROR=ON` (default OFF, so end-user builds survive new compiler warnings). CI and `tools/release.sh` turn it on; `tools/install.sh` leaves it off and skips the two repository checks.
- Scripts pass `shellcheck`.
- Files over 300 lines are flagged, over 500 fail (tests: 500 / 800).
- Tests never run the helper's real commands: `test_helper` only checks that wrong argument lists end with status 2, and when the tests run as root it starts the helper as uid 65534, so an argument list accepted by mistake would stop at the root check instead of changing the machine.

## CI

`.github/workflows/ci.yml` runs on every push and pull request, on `ubuntu-24.04`:

1. Build with `PCMON_WERROR=ON`, run every `ctest` test (the repository checks included), and `shellcheck tools/*.sh`.
2. The same build with GCC `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined` (Debug, C and C++), then every `ctest` test.

Both install `g++`, so `cxx_headers` runs in both.
