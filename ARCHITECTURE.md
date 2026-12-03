# Architecture

```
src/core/   sensor library, GLib only (no GTK)  -> libpcmon_core.a, pcmon-sensors
src/ui/     GTK 4 window                        -> pcmon
data/       icon (pcmon.svg, pcmon.png 512 px) and the .desktop entry
tests/      GLib g_test programs on a fake /sys + /proc tree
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
| `settings`, `format` | settings file; display names and number formatting |

Everything takes a root path (`/` in production), so tests build a fake machine in a temp folder. External helpers (`lspci`, `nvidia-smi`) only run when the root is `/`, and `nvidia-smi` only when an NVIDIA card is present.

Every system fan has a stable id, `<chip>/fan<N>` (hwmon chip name and `fanN_input` number), or `<chip>@<device>/fan<N>` when two chips share a name. It is the fan's key in the `[fans]` group of `settings.ini` and its `"id"` in the `pcmon-sensors` JSON. There are no built-in fan names.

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
