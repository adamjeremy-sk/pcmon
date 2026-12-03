# Handoff

## State (2026-12-02)

- The sensor library, settings, formatting and the GTK 4 window build and run. `ctest` runs the unit tests on a fake machine plus the two repository checks.
- An audit on 2026-12-02 found issues; they are being fixed on branch `audit-fixes`. CI (`.github/workflows/ci.yml`) and the `PCMON_WERROR` option come with those fixes.
- pcmon will be absorbed into the author's larger C++17 / GTK 4 application; until then it is developed as its own program.

## Planned work

1. `pcmon-sensors --capture DIR`: copy the sysfs and proc files pcmon reads into a test fixture. With it, add fixtures for other machine shapes: an AMD Ryzen desktop, a laptop with labelled fans, a machine with two fan chips.
2. Core as a library for the host application: rename the `pc_` / `Pc` / `PC_` prefix to `pcmon_` / `Pcmon` / `PCMON_`, add C++ guards (`G_BEGIN_DECLS` / `G_END_DECLS`) to the `src/core` headers, and document the threading contract (which calls may run on which thread, who owns what).
3. Real-hardware checks still needed: NVIDIA cards (`nvidia-smi`) and AMD integrated graphics.

The host application and standalone pcmon will share `~/.config/pcmon/settings.ini`; sharing it safely needs a re-read before save or a file monitor (today the last writer wins).

## Ideas, not decided

- Smaller raster icon sizes (only the SVG and a 512 px PNG are installed).
- "Light" cannot override a desktop that uses a dark GTK theme by name.
