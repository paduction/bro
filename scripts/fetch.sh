#!/usr/bin/env bash
# Fetches Chromium at CHROMIUM_VERSION (shallow, ≈45 Go) and links //bro into the tree.
# Re-run after bumping CHROMIUM_VERSION, then run scripts/patch.sh.
source "$(dirname "$0")/env.sh"

[[ -x "$DEPOT_TOOLS/gclient" ]] || die "depot_tools absent : lancer scripts/bootstrap.sh"

mkdir -p "$CHROMIUM_DIR"
cd "$CHROMIUM_DIR"

if [[ ! -f .gclient ]]; then
  log "Création de .gclient"
  cat > .gclient <<'EOF'
solutions = [{
  "name": "src",
  "url": "https://chromium.googlesource.com/chromium/src.git",
  "managed": False,
  "custom_deps": {},
  # PGO profiles are required for official (release) builds.
  "custom_vars": {"checkout_pgo_profiles": True},
}]
EOF
fi

if [[ -d "$CHROMIUM_SRC/.git" && -n "$(git -C "$CHROMIUM_SRC" status --porcelain)" ]]; then
  die "chromium/src contient des modifications non commitées : les committer (ou les jeter) avant de resynchroniser."
fi

log "Synchronisation de Chromium $CHROMIUM_VERSION (long : 1 à 2 h la première fois)…"
# On a branch (bro), gclient would rebase it onto the new tag; detached, it
# checks the tag out. The patches go back on with scripts/patch.sh.
[[ -d "$CHROMIUM_SRC/.git" ]] && git -C "$CHROMIUM_SRC" checkout -q --detach
gclient sync --nohooks --no-history -D --revision "src@refs/tags/$CHROMIUM_VERSION"
git -C "$CHROMIUM_SRC" branch -f "$BASE_BRANCH" HEAD

log "Hooks (toolchains, binaires précompilés)…"
gclient runhooks

ln -sfn "$BRO_ROOT/app" "$CHROMIUM_SRC/bro"
grep -qx '/bro' "$CHROMIUM_SRC/.git/info/exclude" 2>/dev/null || echo '/bro' >> "$CHROMIUM_SRC/.git/info/exclude"

log "Chromium $CHROMIUM_VERSION prêt dans $CHROMIUM_SRC (branche $BASE_BRANCH)."
log "Étape suivante : scripts/patch.sh puis scripts/build.sh"
