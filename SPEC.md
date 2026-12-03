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
| Memory | RAM used / total, percent | `/proc/meminfo` (used = total - available) |

Behaviour:

- **Every GPU found is shown**, one section each. An integrated GPU has no VRAM and usually no sensors, so it shows "shared with system RAM". An Intel GPU counts as integrated only at PCI slot `00:02.0`.
- **nvidia-smi only runs when an NVIDIA card is present.**
- **Anything that does not exist is not shown.** A missing fan sensor never breaks the window.
- **Fan names** are set in Options (one name box per detected fan) and saved in the `[fans]` group of `settings.ini`. There are **no default names**.
- **Fan keys** are stable: `<chip>/fan<N>`, from the hwmon chip name and the `fanN_input` file (for example `nct6687/fan1`). If two chips have the same name, the key includes the device: `<chip>@<device>/fan<N>`. `pcmon-sensors` prints the key as each fan's `"id"`.
- **Named fans are always shown, even at 0 RPM**, so a stopped fan stands out. Unnamed system fans show under their sensor label (for example `nct6687 fan1`) while spinning and are hidden at 0 RPM (empty headers report 0). GPU fans are always shown, since 0 RPM is normal at idle.
- **Colours:** temperatures turn orange at 75% and red at 90% of the sensor's own critical temperature; VRAM, RAM and load turn orange at 70% and red at 90%.
- **Refresh:** every 1 second. `--interval` accepts 0.1 to 3600 seconds (smaller values are raised to 0.1); a value that is not a number, or is above 3600, exits with an error.
- **Options** (saved in `~/.config/pcmon/settings.ini`): Theme (System / Light / Dark, default System), Always on top, opacity slider (30-100%, enabled only while on top), show or hide the "shared with system RAM" line, and fan names. With that line off, an integrated GPU that has nothing else to show is hidden entirely.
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
- Always on top uses libX11 (`_NET_WM_STATE_ABOVE`), because GTK 4 removed `gtk_window_set_keep_above`. **It works on X11 only**: Wayland gives applications no way to ask for it, so the box is disabled there.
- The colours are theme-neutral, so dark mode only flips the GTK theme variant.
- Licence: GPL-3.0-or-later, SPDX headers in every source file.

## Known limits

- **Fan sensors depend on drivers.** AMD GPU fans work out of the box. Motherboard fans only appear if the kernel has a driver for the board's chip loaded (see "Motherboard fans" in `README.md`).
- **Intel iGPU temperature** is normally not exposed separately; it shares the CPU package sensor. **Intel iGPU load** needs root (`intel_gpu_top`), so it is not shown.
- **CPU load is overall**, one number across all cores, measured between updates.
- **NVIDIA support and AMD integrated graphics are untested on real hardware.** NVIDIA cards are read through `nvidia-smi`.
