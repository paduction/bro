#!/usr/bin/env bash
# Renders app/branding/{icon,logo}.svg to 2048 px PNG masters with Bro's own (Skia) renderer,
# the only one here that handles their gradients, <use> and blur filters faithfully.
# Run after changing an SVG; the masters are committed, so scripts/rebrand.py never needs a renderer.
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
app=$(ls -d "$CHROMIUM_SRC/out/$BRO_PLATFORM-$config"/*.app 2>/dev/null | grep -v ' Helper' | head -1)
[[ -n "$app" ]] || die "Aucun build $config : lancer scripts/build.sh $config"
browser="$app/Contents/MacOS/$(basename "$app" .app)"

branding="$BRO_ROOT/app/branding"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$branding/masters"

for name in icon logo; do
  # 1024×1024 CSS px at 2× = 2048 px; the SVG keeps its aspect ratio, centered.
  cat > "$work/$name.html" <<EOF
<!doctype html><style>html,body{margin:0;background:transparent}
img{display:block;width:1024px;height:1024px;object-fit:contain}</style>
<img src="file://$branding/$name.svg">
EOF
  "$browser" --headless --hide-scrollbars --force-device-scale-factor=2 \
    --window-size=1024,1024 --default-background-color=00000000 \
    --user-data-dir="$work/profile" --allow-file-access-from-files \
    --screenshot="$branding/masters/$name.png" "file://$work/$name.html" >/dev/null 2>&1
  log "app/branding/masters/$name.png"
done
