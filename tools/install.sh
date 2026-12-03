#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Builds pcmon and installs it with its menu entry and icon (or removes it again).
set -euo pipefail

prefix="$HOME/.local"
uninstall=0
run_tests=1

usage() {
  cat <<'USAGE'
Usage: tools/install.sh [--prefix DIR] [--skip-tests] [--uninstall]

  --prefix DIR   install under DIR (default: ~/.local). Run the script as
                 yourself, not with sudo: if DIR is not writable (for example
                 /usr/local), only the final copy step is run with sudo.
  --skip-tests   do not run the unit tests before installing
  --uninstall    remove what a previous install put under the prefix
USAGE
}

while [ $# -gt 0 ]; do
  case "$1" in
    --prefix) prefix="${2:?--prefix needs a folder}"; shift 2 ;;
    --skip-tests) run_tests=0; shift ;;
    --uninstall) uninstall=1; shift ;;
    -h | --help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done

case "$prefix" in
  /*) ;;
  *) prefix="$PWD/$prefix" ;;
esac

source_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# What the install() rules in CMakeLists.txt put under the prefix.
installed_files=(
  "$prefix/bin/pcmon"
  "$prefix/bin/pcmon-sensors"
  "$prefix/libexec/pcmon/pcmon-swap-helper"
  "$prefix/share/polkit-1/actions/io.github.adamjeremy_sk.Pcmon.policy"
  "$prefix/share/applications/io.github.adamjeremy_sk.Pcmon.desktop"
  "$prefix/share/icons/hicolor/scalable/apps/pcmon.svg"
  "$prefix/share/icons/hicolor/512x512/apps/pcmon.png"
)

# The prefix, or the nearest folder above it that exists, decides whether sudo is needed.
use_sudo=0
if [ "$(id -u)" -ne 0 ]; then
  existing="$prefix"
  while [ ! -e "$existing" ]; do
    existing="$(dirname "$existing")"
  done
  if [ ! -w "$existing" ]; then
    if ! command -v sudo >/dev/null 2>&1; then
      printf '%s is not writable and sudo is not available.\n' "$prefix" >&2
      exit 1
    fi
    use_sudo=1
  fi
fi

# Runs a command that writes under the prefix, with sudo when the prefix needs it.
as_installer() {
  if [ "$use_sudo" -eq 1 ]; then
    sudo "$@"
  else
    "$@"
  fi
}

refresh_caches() {
  if command -v update-desktop-database >/dev/null 2>&1; then
    as_installer update-desktop-database "$prefix/share/applications" 2>/dev/null || true
  fi
  if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    as_installer gtk-update-icon-cache -q -t "$prefix/share/icons/hicolor" 2>/dev/null || true
  fi
}

if [ "$uninstall" -eq 1 ]; then
  as_installer rm -f "${installed_files[@]}"
  if [ -d "$prefix/libexec/pcmon" ]; then
    as_installer rmdir "$prefix/libexec/pcmon" 2>/dev/null || true # only when empty
  fi
  refresh_caches
  printf 'Removed pcmon from %s\n' "$prefix"
  printf 'Your settings in ~/.config/pcmon were kept.\n'
  if [ -e /etc/sysctl.d/99-pcmon-swappiness.conf ]; then
    printf 'So was /etc/sysctl.d/99-pcmon-swappiness.conf (swappiness kept after restart);\n'
    printf 'remove it with sudo rm to go back to the default at the next boot.\n'
  fi
  exit 0
fi

missing=()
for tool in cmake gcc pkg-config; do
  command -v "$tool" >/dev/null 2>&1 || missing+=("$tool")
done
if ! pkg-config --exists gtk4 2>/dev/null; then
  missing+=("libgtk-4-dev")
elif ! pkg-config --exists 'gtk4 >= 4.12' 2>/dev/null; then
  printf 'pcmon needs GTK 4.12 or newer; this system has %s.\n' "$(pkg-config --modversion gtk4)" >&2
  exit 1
fi
if [ ${#missing[@]} -gt 0 ]; then
  printf 'Missing: %s\n' "${missing[*]}" >&2
  printf 'On Ubuntu: sudo apt install cmake gcc pkg-config libgtk-4-dev libx11-dev\n' >&2
  exit 1
fi
if ! pkg-config --exists x11 2>/dev/null; then
  printf 'Note: libx11-dev not found, so "Always on top" will be disabled.\n'
  printf '      Install it (sudo apt install libx11-dev) and run this again to enable it.\n'
fi

if [ "$(id -u)" -eq 0 ]; then
  # Never leave root-owned files in the source tree: build in a temporary folder instead.
  build_dir="$(mktemp -d "${TMPDIR:-/tmp}/pcmon-build.XXXXXX")"
  trap 'rm -rf "$build_dir"' EXIT
  printf 'Running as root: building in %s (removed afterwards).\n' "$build_dir"
else
  build_dir="$source_dir/build"
  if [ -e "$build_dir" ] && [ ! -w "$build_dir" ]; then
    printf '%s is not writable (left over from a run as root?).\n' "$build_dir" >&2
    printf 'Remove it with: sudo rm -rf %q\n' "$build_dir" >&2
    exit 1
  fi
fi

# Warnings stay warnings here (PCMON_WERROR=OFF): a newer compiler must not break the install.
cmake -S "$source_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DPCMON_WERROR=OFF \
  -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build_dir" -j "$(nproc)"
if [ "$run_tests" -eq 1 ]; then
  # The repository checks (headers, clang-format version) are for developers, not for installs.
  ctest --test-dir "$build_dir" --output-on-failure -E '^(Format\.Check|SourceCheck\.Repo)$'
fi
if [ "$use_sudo" -eq 1 ]; then
  printf '\n%s is not writable by you; installing with sudo.\n' "$prefix"
  sudo "$(command -v cmake)" --install "$build_dir"
  # cmake --install writes install_manifest.txt into the build folder; owned by root, it would
  # block the next install. The folder is yours, so removing it needs no sudo.
  rm -f "$build_dir/install_manifest.txt"
else
  cmake --install "$build_dir"
fi
refresh_caches

printf '\nInstalled pcmon to %s\n' "$prefix"
if ! command -v pkexec >/dev/null 2>&1; then
  printf 'Note: pkexec was not found, so "Move swap to RAM" and Swappiness stay disabled.\n'
  printf '      Install it (sudo apt install pkexec) to use them.\n'
fi
if [ "$prefix" != /usr ]; then
  printf 'Note: polkit reads actions only from /usr/share/polkit-1/actions, so swap changes\n'
  printf '      ask with the generic pkexec password prompt (see "Swap" in README.md).\n'
fi
case ":$PATH:" in
  *":$prefix/bin:"*) ;;
  *) printf 'Note: %s/bin is not on your PATH; log out and in again, or add it.\n' "$prefix" ;;
esac
printf 'Start it from your application menu, or run: pcmon\n'
