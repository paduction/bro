#!/usr/bin/env bash
# Writes every hand-made commit of bro-base..bro in chromium/src back to patches/.
# Workflow: edit Chromium files, commit in chromium/src (one commit = one patch), run this.
# Generated commits (subject starting with GENERATED_MARKER) are skipped: scripts recreate them.
source "$(dirname "$0")/env.sh"

cd "$CHROMIUM_SRC"
[[ "$(git rev-parse --abbrev-ref HEAD)" == "$WORK_BRANCH" ]] || die "chromium/src n'est pas sur la branche $WORK_BRANCH"
[[ -z "$(git status --porcelain)" ]] || die "Modifications non commitées : les committer d'abord (un commit = un patch)"

rm -f "$PATCHES_DIR"/*.patch
n=0
while read -r sha subject; do
  [[ "$subject" == "$GENERATED_MARKER"* ]] && continue
  n=$((n + 1))
  git format-patch -q -1 --zero-commit --no-signature --no-stat \
    --start-number "$n" -o "$PATCHES_DIR" "$sha"
done < <(git log --reverse --format='%H %s' "$BASE_BRANCH..$WORK_BRANCH")
log "$n patch(s) exporté(s) dans patches/"
