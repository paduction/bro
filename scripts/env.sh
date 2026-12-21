#!/usr/bin/env bash
# Shared environment for the Bro build scripts. Source it, don't run it.
set -euo pipefail

BRO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CHROMIUM_VERSION="$(tr -d '[:space:]' < "$BRO_ROOT/CHROMIUM_VERSION")"
CHROMIUM_DIR="$BRO_ROOT/chromium"
CHROMIUM_SRC="$CHROMIUM_DIR/src"
DEPOT_TOOLS="$BRO_ROOT/.tools/depot_tools"
PATCHES_DIR="$BRO_ROOT/patches"
ARGS_DIR="$BRO_ROOT/build/args"

case "$(uname -s)" in
  Darwin) BRO_PLATFORM=mac ;;
  MINGW*|MSYS*|CYGWIN*) BRO_PLATFORM=win ;;
  *) echo "Plateforme non supportée : $(uname -s)" >&2; exit 1 ;;
esac

# The user's python3 (with Pillow, used by scripts/rebrand.py), resolved before
# /usr/bin is put first below, which would select Apple's bare python3.
BRO_PYTHON="${BRO_PYTHON:-$(command -v python3)}"

# /usr/local/bin/git can be too old for depot_tools; Apple's git in /usr/bin is kept current.
if [[ "$BRO_PLATFORM" == mac ]]; then
  export PATH="$DEPOT_TOOLS:/usr/bin:$PATH"
else
  export PATH="$DEPOT_TOOLS:$PATH"
fi

# Branch layout inside chromium/src:
#   bro-base : the pristine upstream commit for CHROMIUM_VERSION
#   bro      : bro-base + every patch from patches/
BASE_BRANCH=bro-base
WORK_BRANCH=bro
# Subject prefix of commits produced by scripts (not exported as patches).
GENERATED_MARKER="[bro-generated]"

log() { printf '\033[1;35m[bro]\033[0m %s\n' "$*"; }
die() { printf '\033[1;31m[bro]\033[0m %s\n' "$*" >&2; exit 1; }
