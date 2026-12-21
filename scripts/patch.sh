#!/usr/bin/env bash
# Rebuilds the `bro` branch: bro-base + every patches/*.patch, in filename order.
# An existing `bro` branch is backed up first, so nothing is ever lost.
source "$(dirname "$0")/env.sh"

cd "$CHROMIUM_SRC"
git rev-parse --verify -q "$BASE_BRANCH" >/dev/null || die "Branche $BASE_BRANCH absente : lancer scripts/fetch.sh"
[[ -z "$(git status --porcelain)" ]] || die "Modifications non commitées dans chromium/src : committer puis scripts/export-patches.sh"

if git rev-parse --verify -q "$WORK_BRANCH" >/dev/null \
   && [[ "$(git rev-parse "$WORK_BRANCH")" != "$(git rev-parse "$BASE_BRANCH")" ]]; then
  backup="$WORK_BRANCH-backup-$(date +%Y%m%d-%H%M%S)"
  git branch -f "$backup" "$WORK_BRANCH"
  log "Ancienne branche $WORK_BRANCH sauvegardée sous $backup"
fi

git checkout -q -B "$WORK_BRANCH" "$BASE_BRANCH"

export GIT_COMMITTER_NAME="bro-patch" GIT_COMMITTER_EMAIL="bro-patch@localhost"
shopt -s nullglob
patches=("$PATCHES_DIR"/*.patch)
for p in "${patches[@]}"; do
  log "Application de $(basename "$p")"
  git am -q --3way "$p" || die "Échec sur $(basename "$p") : résoudre puis 'git am --continue' dans chromium/src, et enfin scripts/export-patches.sh"
done
log "${#patches[@]} patch(s) appliqué(s) sur $WORK_BRANCH."

# Name, strings and icons are generated from app/branding/, never stored as patches.
"$BRO_PYTHON" "$BRO_ROOT/scripts/rebrand.py" "$CHROMIUM_SRC"
git add -A
git -c user.name="bro-patch" -c user.email="bro-patch@localhost" \
  commit -q -m "$GENERATED_MARKER Rebranding (scripts/rebrand.py)"
log "Rebranding appliqué."
