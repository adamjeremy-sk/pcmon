# pcmon: spec

A small always-visible GTK 4 window that shows the health of a Linux PC at a glance: compact, bars with green / orange / red, an Options popover, and a Close button. It runs on any Linux PC; nothing in it is specific to one machine.

pcmon started as a C port of a Python prototype.

Status: the behaviour below is **decided**, except where marked *Proposed*.

## What it shows

| Section | Readings | Source |
|---|---|---|
| CPU | Load %, package temperature (bar vs. critical temp) | `/proc/stat` (busy time between updates); hwmon `coretemp` / `k10temp`, fallback thermal zone |
| Each GPU | Load %, temperatures (edge / junction / memory on AMD), VRAM used / total, fan | sysfs `gpu_busy_percent`, hwmon, `mem_info_vram_*`; `nvidia-smi` for NVIDIA |
| Fans | Every named system fan, and every unnamed one that is spinning, in RPM | hwmon `fan*_input` |
| Memory | RAM used / total, percent; swap used / total, percent; "Move swap to RAM" | `/proc/meminfo` (used = total - available; swap used = SwapTotal - SwapFree) |

Behaviour:

- **Every GPU found is shown**, one section each. An integrated GPU has no VRAM and usually no sensors, so it shows "shared with system RAM". An Intel GPU counts as integrated only at PCI slot `00:02.0`.
- **nvidia-smi only runs when an NVIDIA card is present.**
- **Anything that does not exist is not shown.** A missing fan sensor never breaks the window.
- **Fan names** are set in Options (one name box per detected fan) and saved in the `[fans]` group of `settings.ini`. There are **no default names**.
- **Fan keys** are stable: `<chip>/fan<N>`, from the hwmon chip name and the `fanN_input` file (for example `nct6687/fan1`). If two chips have the same name, the key includes the device: `<chip>@<device>/fan<N>`. `pcmon-sensors` prints the key as each fan's `"id"`.
- **Named fans are always shown, even at 0 RPM**, so a stopped fan stands out. Unnamed system fans show under their sensor label (for example `nct6687 fan1`) while spinning and are hidden at 0 RPM (empty headers report 0). GPU fans are always shown, since 0 RPM is normal at idle.
- **Colours:** temperatures turn orange at 75% and red at 90% of the sensor's own critical temperature; VRAM, RAM, swap and load turn orange at 70% and red at 90%.
- **Refresh:** every 1 second. `--interval` accepts 0.1 to 3600 seconds (smaller values are raised to 0.1); a value that is not a number, or is above 3600, exits with an error.
- **Options** (saved in `~/.config/pcmon/settings.ini`): Theme (System / Light / Dark, default System), Always on top, opacity slider (30-100%, enabled only while on top), show or hide the "shared with system RAM" line, and fan names. With that line off, an integrated GPU that has nothing else to show is hidden entirely. Options also holds Swappiness (below), which is a system setting and not saved in `settings.ini`.
- **Swap row:** "Swap" under RAM, as `1.2 / 8.0 GiB  (15%)` with a bar. Hidden when SwapTotal is 0.
- **Move swap to RAM** (button under the swap row, hidden with it, except while a move runs or its outcome is shown: swap is briefly 0 while an area is off): reads everything in swap back into RAM. Enabled only when it fits: need = SwapTotal - SwapFree - SwapCached (bytes in swap with no copy in RAM), reserve = the larger of 512 MiB and 5% of MemTotal, and it fits only if need > 0 and need + reserve <= MemAvailable. Otherwise the button is greyed out and its tooltip says why ("Nothing in swap", "Needs 6.1 GiB free RAM (plus 1.6 GiB reserve); 4.3 GiB available", "pkexec is not installed", ...). While a move runs the button reads "Moving…" and is greyed out, and the window keeps updating; afterwards a dim line under it says "Moved to RAM", "Cancelled" or the error. The helper checks the rule again before it starts and before each further swap area, then turns the areas off and on one at a time (`swapoff(2)` / `swapon(2)`), highest priority first, each with its old priority; never `swapoff -a`, which would not bring back zram or other areas missing from fstab. If turning an area off fails it stops. Each area it turns off is turned back on before the next one is touched; one that cannot be is reported loudly and ends the move. Closing the window does not stop a move.
- **Swappiness** (Options): the current `/proc/sys/vm/swappiness` in a 0-200 box, an Apply button and "Keep after restart". Apply sets the value at once. Ticked, it also writes `/etc/sysctl.d/99-pcmon-swappiness.conf` (`vm.swappiness = N`); unticked, it deletes that file if it exists. The box starts ticked when the file exists. The outcome or error shows in a dim line.
- **Privilege:** pcmon never runs as root. The two actions above run `pcmon-swap-helper` through `pkexec`, which shows the desktop's password dialog (polkit action `io.github.adamjeremy_sk.Pcmon.manage-swap`, `auth_admin_keep`). If `pkexec` is missing, both are disabled with that reason. If the dialog is dismissed the outcome is "Cancelled"; with no polkit agent running it is "No password prompt is available (no polkit agent running)".
- **A settings file that cannot be parsed** is not lost: pcmon prints an error, keeps a copy as `settings.ini.bad`, and starts with the defaults.

## Deliberately left out

- Disk and network usage (decided 2026-11-18).
- Clocks and power draw. Easy to add later from the same sources.
- History graphs. Numbers and bars only.

## Design

- Plain C (GNU C11) with GLib, GTK 4. No C++.
- `src/core` reads the hardware and knows nothing about GTK. `src/ui` is the window. `pcmon-sensors` prints what was detected as JSON.
- pcmon will be absorbed into a larger C++17 / GTK 4 application (GPL-3.0-or-later). Until then it is developed as its own program; that application can already pull in `src/core` with CMake's `add_subdirectory()`. pcmon is not shipped on its own outside that application.
- Standalone pcmon and that application share `~/.config/pcmon/settings.ini`.
- Sensors are read on a background thread so a slow driver cannot freeze the window.
- Root work is done only by `pcmon-swap-helper`, a small libc-only program with exactly two commands, started through `pkexec`. It shares the fit rule and the `/proc` parsing with the window (`src/core/swapplan.c`), so both decide the same way.
- Always on top uses libX11 (`_NET_WM_STATE_ABOVE`), because GTK 4 removed `gtk_window_set_keep_above`. **It works on X11 only**: Wayland gives applications no way to ask for it, so the box is disabled there.
- The colours are theme-neutral, so dark mode only flips the GTK theme variant.
- Licence: GPL-3.0-or-later, SPDX headers in every source file.

## Known limits

- **Fan sensors depend on drivers.** AMD GPU fans work out of the box. Motherboard fans only appear if the kernel has a driver for the board's chip loaded (see "Motherboard fans" in `README.md`).
- **Intel iGPU temperature** is normally not exposed separately; it shares the CPU package sensor. **Intel iGPU load** needs root (`intel_gpu_top`), so it is not shown.
- **CPU load is overall**, one number across all cores, measured between updates.
- **NVIDIA support and AMD integrated graphics are untested on real hardware.** NVIDIA cards are read through `nvidia-smi`.
- **The swap move and the swappiness write are untested on a real machine** (the development container has no swap and must not change sysctl settings); only the helper's argument checks and the shared rules are covered by tests.
- **A swap area's `discard` option is lost** when it is turned back on: `/proc/swaps` does not say which areas have it.
- **polkit reads policies only from `/usr/share/polkit-1/actions`.** Installed under another prefix, pkexec uses its generic "run a program as another user" prompt and asks every time.
