#!/usr/bin/env bash
# Usage: scripts/sparkle.sh
# Fetches Sparkle (https://sparkle-project.org, MIT), which installs Bro's
# updates (app/browser/ui/sparkle_updater.h), into .tools/sparkle-<version>:
# its framework (put into Bro.app by scripts/package-dmg.sh) and its tools
# (sign_update, used by site/deploy.sh). Prints that folder.
#
# The update signing key (EdDSA) is in the login keychain, account "bro"
# (made once: .tools/sparkle-*/bin/generate_keys --account bro); the app
# carries its public half, SPARKLE_PUBLIC_KEY. Lose the private one and the
# Bros already installed can no longer update: keep a copy of it
# (generate_keys --account bro -x <file>) somewhere safe.
source "$(dirname "$0")/env.sh"

SPARKLE_VERSION=2.10.1
SPARKLE_SHA256=1a856d2a9edb8e628de88121d7be04cf0e2167f8641650b78fca00b14244cf27
SPARKLE_PUBLIC_KEY=IkHFgRwr7S38C4QN6M1stXd7lZXgNFSWc1zffs9QvGY=

sparkle_dir="$BRO_ROOT/.tools/sparkle-$SPARKLE_VERSION"
if [[ ! -d "$sparkle_dir/Sparkle.framework" ]]; then
  archive="$BRO_ROOT/.tools/Sparkle-$SPARKLE_VERSION.tar.xz"
  log "Téléchargement de Sparkle $SPARKLE_VERSION" >&2
  curl -fsSL -o "$archive" \
    "https://github.com/sparkle-project/Sparkle/releases/download/$SPARKLE_VERSION/Sparkle-$SPARKLE_VERSION.tar.xz"
  [[ "$(shasum -a 256 "$archive" | cut -d' ' -f1)" == "$SPARKLE_SHA256" ]] ||
    die "Empreinte de Sparkle inattendue : $archive"
  rm -rf "${sparkle_dir:?}"
  mkdir -p "$sparkle_dir"
  tar -xJf "$archive" -C "$sparkle_dir"
  rm -f "$archive"
fi
# When sourced (package-dmg.sh), the variables are enough.
[[ "${BASH_SOURCE[0]}" == "$0" ]] && echo "$sparkle_dir"
true
