#!/usr/bin/env bash
# Usage: scripts/adblock-lists.sh [dev|release]
# Downloads the filter lists Bro ships and converts them to the unindexed
# ruleset of Chromium's subresource filter (app/adblock/data/filters.dat, with
# its version: the download date; Bro indexes it on first start) and to the
# cosmetic rules of Bro's page agent (app/adblock/data/cosmetic.dat).
# Needs the converter: scripts/build.sh <config> ruleset_converter.
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
converter="$CHROMIUM_SRC/out/$BRO_PLATFORM-$config/ruleset_converter"
[[ -x "$converter" ]] || die "Convertisseur absent : scripts/build.sh $config ruleset_converter"

# EasyList (ads), EasyPrivacy (trackers), Liste FR (French sites). Their
# licence (GPLv3 or CC BY-SA 3.0) is shipped with the ruleset.
lists=(
  "https://easylist.to/easylist/easylist.txt"
  "https://easylist.to/easylist/easyprivacy.txt"
  "https://easylist-downloads.adblockplus.org/liste_fr.txt"
)

work="$BRO_ROOT/.tools/adblock"
data="$BRO_ROOT/app/adblock/data"
mkdir -p "$work" "$data"

inputs=()
for url in "${lists[@]}"; do
  file="$work/$(basename "$url")"
  log "Téléchargement de $url"
  curl -fsSL --retry 3 -o "$file" "$url" || die "Échec du téléchargement : $url"
  inputs+=("$file")
done

# Only URL rules: the subresource filter blocks requests, it does not hide
# elements. Rules with options it does not know are skipped (logged).
log "Conversion en ruleset Chromium"
"$converter" --input_format=filter-list --output_format=unindexed-ruleset \
  --input_files="$(IFS=,; echo "${inputs[*]}")" \
  --output_file_url="$data/filters.dat" 2> "$work/skipped.log" ||
  die "Échec de la conversion (voir $work/skipped.log)"
log "$(grep -c 'ERROR' "$work/skipped.log") règle(s) ignorée(s), détail dans $work/skipped.log"

# What the subresource filter cannot do (element hiding, scriptlets), plus
# Bro's own rules, for Bro's page agent.
log "Règles cosmétiques"
"$BRO_PYTHON" "$BRO_ROOT/scripts/adblock_cosmetic.py" "$data/cosmetic.dat" \
  "${inputs[@]}" "$BRO_ROOT/app/adblock/bro_rules.txt" ||
  die "Échec de la compilation des règles cosmétiques"

date -u +%Y.%m.%d.%H%M > "$data/VERSION"
cat > "$data/LICENSE" <<'EOF'
Bro bundles filter rules derived from EasyList, EasyPrivacy and Liste FR
(https://easylist.to), by The EasyList authors, dual licensed under the
GNU General Public License version 3 and Creative Commons
Attribution-ShareAlike 3.0 Unported.
EOF
log "Ruleset $(cat "$data/VERSION") : $(du -h "$data/filters.dat" | cut -f1)"
