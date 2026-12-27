#!/bin/bash

# Builds barstat when it is missing or older than its source, and prints the
# binary's path. sketchybarrc runs this on every load, so a fresh checkout
# needs no extra step. Requires the Xcode Command Line Tools (cc).
#
# The binary goes to ~/.cache, not here: it must stay out of git, and writing
# into the config directory would trigger sketchybar's hotload again.

set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/barstat.c"
OUT_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/sketchybar"
OUT="$OUT_DIR/barstat"

if [ ! -x "$OUT" ] || [ "$SRC" -nt "$OUT" ]; then
  # Without the tools, `cc` would pop up an install dialog.
  xcode-select -p >/dev/null 2>&1
  mkdir -p "$OUT_DIR"
  TMP="$(mktemp "$OUT_DIR/barstat.XXXXXX")"
  trap 'rm -f "$TMP"' EXIT
  cc -O2 -Wall -Wextra -o "$TMP" "$SRC"
  chmod 755 "$TMP"
  mv -f "$TMP" "$OUT"
fi

echo "$OUT"
