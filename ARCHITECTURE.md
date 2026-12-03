# Architecture

```
src/core/   sensor library, GLib only (no GTK)  -> libpcmon_core.a, pcmon-sensors
src/ui/     GTK 4 window                        -> pcmon
data/       icon (pcmon.svg, pcmon.png 512 px) and the .desktop entry
tests/      GLib g_test programs on a fake /sys + /proc tree; machines/ holds captures of other PCs
tools/      install.sh, release.sh, bundle_install.sh, check_sources.sh, check_format.sh
.github/    workflows/ci.yml
```

## core

| File | Job |
|---|---|
| `types` | `PcSnapshot` and its parts (`PcCpu`, `PcGpu`, `PcTemp`, `PcFan`, `PcRam`), `PcOpt` (value or "not available") |
| `fsread` | read and parse small sysfs files; natural-ordered directory globs |
| `hwmon` | temperatures and fans of one hwmon directory |
| `cpu`, `ram` | `/proc/stat`, `/proc/cpuinfo`, `/proc/meminfo`, CPU package temperature |
| `gpu`, `nvidia`, `proc_run` | every GPU from `/sys/class/drm`; `lspci` and `nvidia-smi` helpers with a timeout |
| `sensors` | `pc_sensors_collect()` builds one `PcSnapshot`; the only entry point the UI needs |
| `json` | snapshot as JSON (used by `pcmon-sensors` and the tests) |
| `capture` | `pcmon-sensors --capture`: the files pcmon reads, as one text file; `--load` makes a folder of it again (see "Captures"). `capture_tree` follows links and reads files, `capture_text` is the text format, `capture_load` makes the folder |
| `settings`, `format` | settings file; display names and number formatting |

Everything takes a root path (`/` in production), so tests build a fake machine in a temp folder. External helpers (`lspci`, `nvidia-smi`) only run when the root is `/`, and `nvidia-smi` only when an NVIDIA card is present.

Every system fan has a stable id, `<chip>/fan<N>` (hwmon chip name and `fanN_input` number), or `<chip>@<device>/fan<N>` when two chips share a name. It is the fan's key in the `[fans]` group of `settings.ini` and its `"id"` in the `pcmon-sensors` JSON. There are no built-in fan names.

## Captures

The tests can only prove that pcmon works on the machines they describe. A capture turns any machine into one: `pcmon-sensors --capture FILE [ROOT]` writes the files pcmon's readers look at, and nothing else, into one plain-text file that a tester can mail and that can be checked in under `tests/machines/`. `pcmon-sensors --load FILE DIR` (or `pc_fixture_load` in the tests) makes the folder again, and `pcmon-sensors DIR` then reads what pcmon read on that machine.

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

`main` parses options and starts the `GtkApplication`. `window` owns the settings and sections and redraws on every snapshot. `poller` runs `pc_sensors_collect` on a worker thread and hands each snapshot to the main thread with `g_idle_add`. `options` is the popover. `section`/`row`/`label`/`style` are small widget helpers. `keep_above` sends the X11 request.

Thread rules: only the poller thread touches `PcSensors`; only the main thread touches widgets. A snapshot is owned by whoever holds it. After `pc_poller_stop` the callback is never called again.

## core as a library

pcmon will be absorbed into a larger C++17 / GTK 4 / GtkSourceView 5 application (the host). Until then it is developed as its own program, and the host can already use `src/core`: it pulls pcmon in with `add_subdirectory(path/to/pcmon pcmon)` and links `pcmon_core`, which brings its include path (`src`, so `#include "core/sensors.h"`) and GLib. The CMake files only use `PROJECT_SOURCE_DIR` or paths relative to the current folder, never `CMAKE_SOURCE_DIR`, so pcmon can sit anywhere in the host's tree. As a subproject, pcmon adds no tests and no install rules (`PCMON_BUILD_TESTS`, `PCMON_INSTALL` default to OFF there); the host can also set `PCMON_BUILD_UI=OFF`.

The host and standalone pcmon share `~/.config/pcmon/settings.ini`; today the last one to save wins.

Not done yet (see `HANDOFF.md`): the `pcmon_` prefix rename, C++ guards (`G_BEGIN_DECLS` / `G_END_DECLS`) in the core headers, and a written threading contract for the core.

## Conventions

- Every `.c`, `.h`, `.sh` starts with an SPDX line, the copyright line and a one-line purpose comment (`tools/check_sources.sh` enforces it).
- clang-format 18 (`.clang-format`); `tools/check_format.sh` checks it.
- `-Wall -Wextra` always; `-Werror` only with `-DPCMON_WERROR=ON` (default OFF, so end-user builds survive new compiler warnings). CI and `tools/release.sh` turn it on; `tools/install.sh` leaves it off and skips the two repository checks.
- Scripts pass `shellcheck`.
- Files over 300 lines are flagged, over 500 fail (tests: 500 / 800).

## CI

`.github/workflows/ci.yml` runs on every push and pull request, on `ubuntu-24.04`:

1. Build with `PCMON_WERROR=ON`, run every `ctest` test (the repository checks included), and `shellcheck tools/*.sh`.
2. The same build with GCC `-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined` (Debug), then every `ctest` test.
