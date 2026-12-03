# pcmon

A small GTK 4 window showing CPU load and temperature, every GPU's load / temperatures / VRAM / fan, system fan speeds, and RAM and swap usage. It can also move swap back into RAM and set the kernel's swappiness (see "Swap"). Written in C, for any Linux PC. See `SPEC.md` for details.

pcmon is developed as its own program for now and will later be absorbed into a larger GTK 4 application.

## Requirements

- Ubuntu 24.04 or newer (or another Linux with the same or newer versions of the below)
- CMake 3.28 or newer, GCC, pkg-config
- GTK 4.12 or newer (the code uses `gtk_css_provider_load_from_string`, which is new in 4.12)
- libX11, optional: without it "Always on top" is disabled
- pkexec (polkit), optional and only needed when pcmon runs: without it "Move swap to RAM" and Swappiness are disabled (`sudo apt install pkexec`)

```
sudo apt install cmake gcc pkg-config libgtk-4-dev libx11-dev
```

## Install

```
tools/install.sh                       # builds, tests, installs to ~/.local (menu entry + icon)
tools/install.sh --prefix /usr/local   # for all users
tools/install.sh --uninstall           # removes it again (settings are kept); give the same --prefix
```

Run it as yourself, not with sudo. It builds in `build/` as you, and when the prefix is not writable (such as `/usr/local`) it runs only the final copy step (`cmake --install`) with sudo. If you run it as root anyway, it builds in a temporary folder and deletes it afterwards, so no root-owned files end up in the source tree.

The install build keeps compiler warnings as warnings (`PCMON_WERROR=OFF`) and skips the two repository checks (see "Build and run"). The script tells you if a package is missing.

## Make a release zip

```
tools/release.sh
```

Builds in release mode with `PCMON_WERROR=ON`, runs every test including the repository checks, and writes `dist/pcmon-VERSION-linux-ARCH.zip` plus a `.sha256` file. The version comes from `project(pcmon VERSION ...)` in `CMakeLists.txt`.

The zip holds the programs (`pcmon`, `pcmon-sensors` and the swap helper `libexec/pcmon/pcmon-swap-helper`), the helper's polkit policy, icon, menu entry, README, LICENSE and an `install.sh`:

```
./install.sh                            # to ~/.local
sudo ./install.sh --prefix /usr/local   # for all users
./install.sh --uninstall                # give the same --prefix as for the install
```

It copies each file with `install` (mode 755 for the programs, 644 for the rest), so the installed files belong to whoever runs it, and folders that already exist are left as they are. It writes the helper's full path under the chosen prefix into the polkit policy. The target machine needs the GTK 4 runtime (`sudo apt install libgtk-4-1`) and a GTK/glibc at least as new as the build machine's, so build on the oldest Ubuntu you want to support.

## Build and run

```
sudo apt install cmake gcc g++ pkg-config libgtk-4-dev libx11-dev clang-format shellcheck
cmake -S . -B build -DPCMON_WERROR=ON
cmake --build build -j
./build/src/ui/pcmon
ctest --test-dir build --output-on-failure
```

CMake options:

- `PCMON_WERROR` (default OFF): `-Wall -Wextra` are always on; this turns warnings into errors. Use it when working on pcmon. It is off by default so that a newer compiler cannot break someone's install; CI and `tools/release.sh` turn it on.
- `PCMON_BUILD_UI` (default ON): OFF builds only the sensor library, `pcmon-sensors` and the tests.
- `PCMON_BUILD_TESTS`, `PCMON_INSTALL`: the tests and the install rules. ON when pcmon is the top-level project, OFF when another project includes it with `add_subdirectory()`.

Besides the unit tests, `ctest` runs two repository checks: `SourceCheck.Repo` (file headers and sizes, `tools/check_sources.sh`) and `Format.Check` (clang-format 18 style, `tools/check_format.sh`; skipped without clang-format). When CMake finds a C++ compiler (g++), it also runs `cxx_headers`, which compiles every `src/core` header as C++17, as the larger application will include them; without one that test is left out.

CI (`.github/workflows/ci.yml`) builds on Ubuntu 24.04 with `PCMON_WERROR=ON`, runs every test and `shellcheck tools/*.sh`, then repeats the build and tests with GCC's AddressSanitizer and UndefinedBehaviorSanitizer.

## See what it detected

```
pcmon-sensors                     # once installed
./build/src/core/pcmon-sensors    # from a build
```

Prints every sensor it found as JSON. If something is missing from the window, check here first. Each fan has an `"id"`, the key its name is saved under (see below).

### Share your machine for testing

pcmon's tests run on fake machines made from capture files. A capture is one plain-text file holding the sensor files pcmon reads on a machine; sending yours lets pcmon be tested on your hardware. No root needed:

```
pcmon-sensors --capture my-pc.txt
```

It holds only what pcmon reads: the CPU model name and overall CPU time counters; memory and swap sizes, swap devices or files, swappiness; hwmon chip names, temperatures with their labels and limits, fan speeds and labels; each GPU's PCI vendor, ids and slot, driver, VRAM and load; thermal zone types and temperatures; and, for each GPU, the line `lspci -mm` prints (when lspci is installed) and, with an NVIDIA card, what `nvidia-smi` reports. The only text that could be personal is the path of a swap file. It is plain text, so read it before you send it, by mail or attached to an issue. A file that exists but cannot be read is recorded as such.

To look at someone's capture:

```
pcmon-sensors --load my-pc.txt /tmp/my-pc   # makes the folder (it must be empty or new)
pcmon-sensors /tmp/my-pc                    # what pcmon finds on that machine
```

A capture put in `tests/machines/` becomes a test machine: `ctest` loads every file there and checks that it reads the same after another capture and load; assertions about what pcmon must find on it go in `tests/test_machines.c`. The format is described in `src/core/capture.h` and `ARCHITECTURE.md`.

## Options

- `--interval SECONDS`: time between updates, 0.1 to 3600 (default 1). Smaller values are raised to 0.1. A value that is not a number, or is above 3600, is refused with an error.
- **Options** button in the window:
  - Theme: System, Light or Dark (Dark and Light switch the GTK theme's dark variant; System leaves the desktop's choice alone)
  - Always on top (X11 only), and opacity (30-100%, only while on top)
  - Show or hide the "shared with system RAM" line (hides an integrated GPU's section when it has nothing else to show)
  - Swappiness, with Apply and "Keep after restart" (see "Swap"; not saved in `settings.ini`)
  - Fan names: a box for every detected fan. There are no default names. A named fan is always shown, even at 0 RPM. A fan without a name shows under its sensor label (for example `nct6687 fan1`) while it spins and is hidden at 0 RPM.

Everything is saved to `~/.config/pcmon/settings.ini`, a plain text file you can also edit by hand while pcmon is closed:

```
[window]
theme = dark
always_on_top = true
opacity = 80

[display]
show_shared_memory = false

[fans]
nct6687/fan1 = CPU cooler
nct6687/fan3 = Case fan
```

A fan's key is `<chip>/fan<N>`: the hwmon chip name and the number of its `fanN_input` file. If two chips have the same name, the key also names the device: `<chip>@<device>/fan<N>`. `pcmon-sensors` prints the key of every fan as its `"id"`.

If `settings.ini` exists but cannot be parsed, pcmon prints an error, keeps a copy as `settings.ini.bad` and starts with the defaults.

## Swap

The Memory section shows swap under RAM, for example `1.2 / 8.0 GiB  (15%)`, with the same colours as RAM. It is hidden on a machine without swap.

**Move swap to RAM**, under the swap bar, reads everything that was swapped out back into RAM, for example after a memory-hungry job has ended, so the desktop does not stall later while it trickles back in. It is enabled only when that fits:

- What has to move is the swap in use that RAM does not also hold: `SwapTotal - SwapFree - SwapCached` from `/proc/meminfo`.
- After the move, at least 512 MiB of RAM, or 5% of it if that is more, must still be available: what has to move plus that reserve must fit in `MemAvailable`.

Otherwise the button is greyed out and its tooltip says why, for example "Nothing in swap" or "Needs 6.1 GiB free RAM (plus 1.6 GiB reserve); 4.3 GiB available". The move checks this again just before it starts. It then turns each swap area off, which makes the kernel read the area's pages back into RAM, and on again with the same priority: one area at a time, highest priority first. Several GiB can take a minute or more; the window keeps working meanwhile, and the line under the button then says "Moved to RAM", "Cancelled", or what went wrong. Closing pcmon does not stop a move that has started. Swap areas set up with the `discard` option come back without it (the kernel does not say which areas have it).

**Swappiness**, in Options, is how readily the kernel moves memory to swap: 0 to 200, 60 by default (kernels before 5.8 accept only up to 100). The box shows the current value. Apply sets it at once. With **Keep after restart** ticked, Apply also writes `/etc/sysctl.d/99-pcmon-swappiness.conf`; unticked, Apply deletes that file if it exists, so a value kept earlier does not come back at the next boot. The box starts ticked when the file exists. Uninstalling pcmon leaves the file where it is.

Both need root, and pcmon runs as you. When you click, pcmon runs a small helper, `pcmon-swap-helper` (installed in `libexec/pcmon` under the prefix), through `pkexec`, which shows the desktop's password dialog. The helper only knows these two commands. Without pkexec, both controls are disabled and their tooltips say so.

The install also puts a polkit policy in `share/polkit-1/actions`, so the dialog says "Authentication is required to change swap settings" and asks only once every few minutes. polkit reads policies only from `/usr/share/polkit-1/actions`, though. Under any other prefix, such as `~/.local` or `/usr/local`, everything still works, but the dialog is pkexec's generic "run a program as another user" one and asks every time. Install with `--prefix /usr` to get pcmon's own.

`pcmon-sensors` lists the swap readings in its `"ram"` object: `swap_total`, `swap_used` and `swap_cached` (bytes), `swappiness`, and `available` (RAM, bytes), each `null` when the kernel does not report it.

## Motherboard fans

pcmon shows the fans the kernel reports under `/sys/class/hwmon`. GPU fans usually appear without any setup. Motherboard fans need a kernel driver for the board's monitoring chip, and on many systems it is not loaded automatically.

1. Find the driver:

   ```
   sudo apt install lm-sensors
   sudo sensors-detect
   ```

   It asks before each probe and ends with a list of kernel modules to load.

2. Load the module it suggested and check what pcmon finds:

   ```
   sudo modprobe MODULE
   pcmon-sensors              # fans are listed under "fans"
   ```

   If the module loads but no fans appear, `sudo dmesg | tail` often says why.

3. Load it at every boot:

   ```
   echo MODULE | sudo tee /etc/modules-load.d/MODULE.conf
   ```

   Module options go in `/etc/modprobe.d/`, for example `echo "options nct6683 force=1" | sudo tee /etc/modprobe.d/nct6683.conf`.

Drivers you may meet (which one applies depends on the board; the kernel's hwmon documentation has the details):

- `nct6775`: many Nuvoton chips.
- `it87`: ITE chips. Newer chips may need an out-of-tree build of the driver.
- `nct6683`: Nuvoton NCT6683D/NCT6686D/NCT6687D. It may refuse to load on boards not made by Intel unless given `force=1`; it only reads from the chip.
- `asus-ec-sensors`: extra sensors on some ASUS boards.
- `dell-smm-hwmon`: fans and temperatures on many Dell machines.
- `thinkpad_acpi`: ThinkPad fan; usually loaded already.

pcmon only reads fan speeds; it never changes them. After forcing a driver on, check that the readings look sensible.

## License

GPL-3.0-or-later. See `LICENSE`.
