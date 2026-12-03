#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Installer shipped inside the release zip: copies the prebuilt files under a prefix.
set -euo pipefail

prefix="$HOME/.local"
uninstall=0

while [ $# -gt 0 ]; do
  case "$1" in
    --prefix) prefix="${2:?--prefix needs a folder}"; shift 2 ;;
    --uninstall) uninstall=1; shift ;;
    -h | --help)
      printf 'Usage: ./install.sh [--prefix DIR] [--uninstall]\nDefault prefix: ~/.local\n'
      exit 0 ;;
    *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
  esac
done

case "$prefix" in
  /*) ;;
  *) prefix="$PWD/$prefix" ;; # the polkit policy needs the helper's full path
esac

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
helper=libexec/pcmon/pcmon-swap-helper
policy=share/polkit-1/actions/io.github.adamjeremy_sk.Pcmon.policy

# Everything the release holds, relative to the prefix. Keep in step with the install() rules
# in CMakeLists.txt.
files=(
  bin/pcmon
  bin/pcmon-sensors
  "$helper"
  "$policy"
  share/applications/io.github.adamjeremy_sk.Pcmon.desktop
  share/icons/hicolor/scalable/apps/pcmon.svg
  share/icons/hicolor/512x512/apps/pcmon.png
)

refresh_caches() {
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$prefix/share/applications" 2>/dev/null || true
  fi
  if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t "$prefix/share/icons/hicolor" 2>/dev/null || true
  fi
}

# Creates a folder and any missing parents with mode 755. Folders that already exist are left
# exactly as they are (owner and mode).
make_dir() {
  [ -d "$1" ] && return 0
  make_dir "$(dirname "$1")"
  install -d -m 755 "$1"
}

if [ "$uninstall" -eq 1 ]; then
  for f in "${files[@]}"; do
    rm -f "$prefix/$f"
  done
  rmdir "$prefix/libexec/pcmon" 2>/dev/null || true # only when empty
  refresh_caches
  printf 'Removed pcmon from %s (settings in ~/.config/pcmon were kept).\n' "$prefix"
  if [ -e /etc/sysctl.d/99-pcmon-swappiness.conf ]; then
    printf 'So was /etc/sysctl.d/99-pcmon-swappiness.conf (swappiness kept after restart);\n'
    printf 'remove it with sudo rm to go back to the default at the next boot.\n'
  fi
  exit 0
fi

for f in "${files[@]}"; do
  [ -f "$here/$f" ] || { printf 'This release is incomplete: %s is missing.\n' "$f" >&2; exit 1; }
done

if command -v ldd >/dev/null 2>&1 && ldd "$here/bin/pcmon" 2>/dev/null | grep -q 'not found'; then
  printf 'pcmon needs libraries that are missing:\n' >&2
  ldd "$here/bin/pcmon" | grep 'not found' >&2
  printf 'On Ubuntu: sudo apt install libgtk-4-1\n' >&2
  exit 1
fi

# The policy in the zip names the helper under the prefix the release was built for; polkit
# needs its path under this prefix. The path is escaped for XML, then for sed.
helper_xml="$(printf '%s' "$prefix/$helper" | sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g')"
helper_sed="$(printf '%s' "$helper_xml" | sed -e 's/[\\|&]/\\&/g')"
policy_tmp="$(mktemp)"
trap 'rm -f "$policy_tmp"' EXIT
sed -e "s|\(policykit.exec.path\">\)[^<]*<|\1$helper_sed<|" "$here/$policy" >"$policy_tmp"
if ! grep -qF "policykit.exec.path\">$helper_xml</annotate>" "$policy_tmp"; then
  printf 'Could not write the helper path into %s.\n' "$policy" >&2
  exit 1
fi

# install(1), not cp -a: the copies belong to whoever runs this script (root under sudo), never
# to whoever unpacked the zip, and existing folders such as /usr/local/bin are not touched.
for f in "${files[@]}"; do
  case "$f" in
    bin/* | libexec/*) mode=755 ;;
    *) mode=644 ;;
  esac
  src="$here/$f"
  if [ "$f" = "$policy" ]; then
    src="$policy_tmp"
  fi
  make_dir "$prefix/$(dirname "$f")"
  install -m "$mode" "$src" "$prefix/$f"
done
refresh_caches

printf 'Installed pcmon to %s\n' "$prefix"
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
