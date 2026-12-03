# Handoff

## State (2026-12-02)

- The sensor library, settings, formatting and the GTK 4 window build and run. `ctest` runs the unit tests on a fake machine and on the captures in `tests/machines/`, the C++ header test (when a C++ compiler is found) and the two repository checks. CI (`.github/workflows/ci.yml`) runs them with `PCMON_WERROR=ON` and again under ASan and UBSan.
- pcmon will be absorbed into the author's larger C++17 / GTK 4 application; until then it is developed as its own program.

## Done

- The fixes from the audit of 2026-12-02 (branch `audit-fixes`), with CI and the `PCMON_WERROR` option.
- `pcmon-sensors --capture FILE [ROOT]` and `--load FILE DIR`, and three synthetic test machines in `tests/machines/`: a Ryzen desktop, a laptop with labelled fans, and two fan chips of the same name.
- Swap: the swap row, "Move swap to RAM", swappiness with "Keep after restart", and the root helper `pcmon-swap-helper` run through pkexec.
- Core as a library: every name in `src` and `tests` starts with `pcmon_`, `Pcmon` or `PCMON_` (renamed from the short prefixes), the `src/core` headers have C++ guards and a C++17 test, and the threading and ownership rules are written down ("Using src/core from another program" in `ARCHITECTURE.md`).

## Planned work

1. Real-hardware checks:
   - on the author's PC: "Move swap to RAM", the swappiness write and its persist file (`/etc/sysctl.d/99-pcmon-swappiness.conf`), and the pkexec password dialog;
   - NVIDIA cards (`nvidia-smi`);
   - AMD integrated graphics.
2. Share `~/.config/pcmon/settings.ini` safely between the host application and standalone pcmon: today the last one to save wins. Re-read the file before saving, or watch it with a file monitor.

How the host application embeds the UI (widget, CSS, theme switching) is the author's job at absorption time.

## Ideas, not decided

- Smaller raster icon sizes (only the SVG and a 512 px PNG are installed).
- "Light" cannot override a desktop that uses a dark GTK theme by name.
