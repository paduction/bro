#!/usr/bin/env bash
# Usage: scripts/ios-adblock-lists.sh [--download]
# Converts the filter lists Bro ships (EasyList and Liste FR for ads,
# EasyPrivacy for trackers: the Mac's, see adblock-lists.sh) for Bro for
# iPhone, into ios/Bro/Resources/Blocklists (not committed):
#   ads.json, trackers.json   WebKit content blocker rules (ios/Tools/blocklists)
#   ads.txt, trackers.txt     the blocked domains, to count what was blocked
# --download fetches the lists again (else those of the Mac's last run).
source "$(dirname "$0")/env.sh"

work="$BRO_ROOT/.tools/adblock"
out="$BRO_ROOT/ios/Bro/Resources/Blocklists"
tool="$BRO_ROOT/ios/Tools/blocklists"
mkdir -p "$work" "$out"

lists=(
  "https://easylist.to/easylist/easylist.txt"
  "https://easylist.to/easylist/easyprivacy.txt"
  "https://easylist-downloads.adblockplus.org/liste_fr.txt"
)
for url in "${lists[@]}"; do
  file="$work/$(basename "$url")"
  if [[ "${1:-}" == --download || ! -s "$file" ]]; then
    log "Téléchargement de $url"
    curl -fsSL --retry 3 -o "$file" "$url" || die "Échec du téléchargement : $url"
  fi
done

log "Conversion pour WebKit"
(cd "$tool" && cargo build --release --quiet) || die "Échec de la compilation du convertisseur"
"$tool/target/release/bro-blocklists" "$out/ads.json" \
  "$work/easylist.txt" "$work/liste_fr.txt" || die "Échec de la conversion (pubs)"
"$tool/target/release/bro-blocklists" "$out/trackers.json" \
  "$work/easyprivacy.txt" || die "Échec de la conversion (traqueurs)"

# The domains blocked whole ("||domain^", no exception, no restriction to
# some sites): what the counter recognizes.
"$BRO_PYTHON" -I - "$work" "$out" <<'PY'
import re, sys, pathlib
work, out = map(pathlib.Path, sys.argv[1:])
rule = re.compile(r'^\|\|([a-z0-9.-]+\.[a-z]{2,})\^(\$(third-party|script|image|subdocument|xmlhttprequest|,)*)?$')
for name, sources in (('ads', ['easylist.txt', 'liste_fr.txt']),
                      ('trackers', ['easyprivacy.txt'])):
    domains = set()
    for source in sources:
        for line in (work / source).read_text(errors='ignore').splitlines():
            m = rule.match(line.strip())
            if m:
                domains.add(m.group(1))
    (out / f'{name}.txt').write_text('\n'.join(sorted(domains)) + '\n')
    print(f'{name}: {len(domains)} domaines')
PY
date +%Y-%m-%d > "$out/VERSION"
log "${out#$BRO_ROOT/}"
