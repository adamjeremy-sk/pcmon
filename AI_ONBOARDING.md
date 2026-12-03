# Notes for an AI assistant

Read `README.md`, `SPEC.md`, `ARCHITECTURE.md`, `HANDOFF.md` first.

## Working rules

- Chat before big changes; do not jump into coding.
- Plain C (GNU C11) + GLib + GTK 4. No C++, except `tests/cxx_headers.cpp`, which checks that the `src/core` headers work from C++.
- Names in `src` and `tests` start with `pcmon_`, `Pcmon` or `PCMON_`; the `src/core` headers keep their C++ guards after the includes (`G_BEGIN_DECLS` / `G_END_DECLS`; a plain `extern "C"` block in the libc-only `swapplan.h`).
- Every source file has the SPDX/copyright/purpose header; run `tools/check_sources.sh` and `tools/check_format.sh`.
- The author builds and commits. Do not run `git commit` or `git init` unless asked.

## Decided

- Behaviour in `SPEC.md` is the spec.
- pcmon will be absorbed into the author's larger application (C++17, GTK 4, GtkSourceView 5, GPL-3.0-or-later). Until then it is developed as its own program, and `src/core` can be pulled into that application with `add_subdirectory()` (see "Using src/core from another program" in `ARCHITECTURE.md`). pcmon is not shipped to anyone outside that application.
- No packaging or distribution plans (no Flatpak, no .deb) and no Wayland always-on-top work. The existing release and install scripts stay as they are.
- How the host application embeds the UI (widget, CSS, theme switching) is the author's job at absorption time; do not plan it.
- No machine-specific defaults: nothing may assume the author's PC (no built-in fan names, chips or paths). It must work on any Linux PC.
- Name `pcmon`; settings `~/.config/pcmon/settings.ini`, shared by standalone pcmon and the host application.
- GPL-3.0-or-later.
- Always on top via libX11; X11 only.
- The old C++ design (`pcmon` with a sensor tree and graphs) was abandoned. A C++17 port was considered and dropped (2026-12-02): pcmon stays C.

## Proposed, not yet agreed

- Anything listed under "Ideas" in `HANDOFF.md`.
