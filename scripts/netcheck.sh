#!/usr/bin/env bash
# Usage: scripts/netcheck.sh [dev|release] [seconds, default 60]
# Starts the browser on a fresh profile, stays idle, and lists every host it contacted.
# Phase 1 goal: no Google host in this list.
source "$(dirname "$0")/env.sh"

config="${1:-dev}"
seconds="${2:-60}"
work="$BRO_ROOT/.tools/netcheck"
rm -rf "$work" && mkdir -p "$work"

"$BRO_ROOT/scripts/run.sh" "$config" --user-data-dir="$work/profile" --no-first-run --use-mock-keychain \
  --log-net-log="$work/netlog.json" --net-log-capture-mode=Default about:blank \
  > "$work/stderr.log" 2>&1 &
pid=$!
log "Navigateur lancé (pid $pid), écoute réseau pendant ${seconds}s…"
sleep "$seconds"
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true

python3 - "$work/netlog.json" <<'EOF'
import json, re, sys
from urllib.parse import urlsplit

path = sys.argv[1]
text = open(path).read()
# A net-log cut short by kill lacks its closing brackets, and may end in the
# middle of an event: keep only complete event lines (one event per line).
try:
    events = json.loads(text)["events"]
except ValueError:
    lines = text.splitlines()
    while lines and not lines[-1].rstrip().endswith("},"):
        lines.pop()
    events = json.loads("\n".join(lines).rstrip().rstrip(",") + "]}")["events"]

hosts = {}
for e in events:
    params = e.get("params") or {}
    for key in ("url", "host"):
        value = params.get(key)
        if not isinstance(value, str):
            continue
        host = urlsplit(value).hostname if "://" in value else value.split(":")[0]
        if host and re.search(r"[a-z]", host) and host not in ("localhost",):
            hosts[host] = hosts.get(host, 0) + 1

google = re.compile(r"(google|gstatic|gvt1|gvt2|googleapis|googleusercontent|doubleclick|youtube|ggpht)\.")
for host in sorted(hosts):
    flag = "GOOGLE" if google.search(host + ".") else "      "
    print(f"{flag}  {host}  ({hosts[host]})")
print(f"\n{sum(1 for h in hosts if google.search(h + '.'))} hôte(s) Google sur {len(hosts)}")
EOF
