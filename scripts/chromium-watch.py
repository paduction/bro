#!/usr/bin/env python3
"""Says whether Bro's Chromium (CHROMIUM_VERSION) is behind Chrome's stable
release on the Mac, and how many security fixes Bro is missing.

Sources: chromiumdash (latest stable version) and the Chrome Releases blog
(the "Stable Channel Update for Desktop" posts, which count the fixes and say
when an exploit exists "in the wild").

    scripts/chromium-watch.py            # summary, in French
    scripts/chromium-watch.py --json     # the same, for other scripts
    scripts/chromium-watch.py --notify   # also a macOS notification when behind

Exit code: 0 up to date, 1 behind, 2 behind with a critical fix or an exploit
in the wild, 3 the sources could not be read.
"""
import html
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DASH = "https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Mac&num=1"
FEED = "https://chromereleases.googleblog.com/feeds/posts/default?max-results=25&start-index={}"
PAGES = 16  # 25 posts a page; ~4 months of posts
WORDS = {"one": 1, "two": 2, "three": 3, "four": 4, "five": 5, "six": 6,
         "seven": 7, "eight": 8, "nine": 9, "ten": 10}


def fetch(url):
    # curl uses the system's certificates; python.org's Python often has none.
    out = subprocess.run(["curl", "-fsSL", "--max-time", "30", "-A", "Mozilla/5.0 (Bro chromium-watch)", url],
                         capture_output=True, text=True)
    if out.returncode:
        raise RuntimeError(out.stderr.strip() or f"curl {out.returncode}")
    return out.stdout


def parse(v):
    return tuple(int(x) for x in v.split("."))


def stable_posts(feed):
    """(date, versions, fixes, critical, in_the_wild, url) per desktop stable post."""
    for e in re.findall(r"<entry>(.*?)</entry>", feed, re.S):
        title = re.search(r"<title[^>]*>(.*?)</title>", e, re.S)
        if not title or "Stable Channel Update for Desktop" not in title.group(1):
            continue
        body = re.search(r"<content[^>]*>(.*?)</content>", e, re.S)
        text = re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", html.unescape(body.group(1) if body else "")))
        head = re.search(r"updated to ([\d./]+)", text)
        versions = []
        if head:
            parts = head.group(1).rstrip(".").split("/")
            base = parts[0]
            versions.append(base)
            for p in parts[1:]:  # "159.0.8154.112/.113"
                versions.append(base.rsplit(".", 1)[0] + p if p.startswith(".") else p)
        n = re.search(r"includes? (\d+|\w+) security fix", text)
        fixes = int(n.group(1)) if n and n.group(1).isdigit() else WORDS.get(n.group(1), 0) if n else 0
        link = next((re.search(r"href=[\"']([^\"']+)", l) for l in re.findall(r"<link[^>]*>", e)
                     if re.search(r"rel=[\"']alternate", l)), None)
        yield {
            "date": re.search(r"<published>(.{10})", e).group(1),
            "versions": [v for v in versions if re.fullmatch(r"\d+\.\d+\.\d+\.\d+", v)],
            "fixes": fixes,
            "critical": len(re.findall(r"\] Critical CVE", text)),
            "in_the_wild": "in the wild" in text,
            "url": link.group(1) if link else "",
        }


def main():
    ours = open(os.path.join(ROOT, "CHROMIUM_VERSION")).read().strip()
    try:
        latest = json.loads(fetch(DASH))[0]["version"]
        posts, complete = [], False
        for page in range(PAGES):
            batch = list(stable_posts(fetch(FEED.format(1 + 25 * page))))
            posts += batch
            # Stop once a post covers a version Bro already has.
            if any(p["versions"] and max(parse(v) for v in p["versions"]) <= parse(ours) for p in batch):
                complete = True
                break
    except Exception as err:  # network, format
        print(f"Impossible de lire les sources de Chrome : {err}", file=sys.stderr)
        return 3

    missing = [p for p in posts if p["versions"] and max(parse(v) for v in p["versions"]) > parse(ours)]
    report = {
        "bro": ours,
        "stable": latest,
        "behind": parse(latest) > parse(ours),
        "new_major": parse(latest)[0] > parse(ours)[0],
        "security_fixes": sum(p["fixes"] for p in missing),
        "critical": sum(p["critical"] for p in missing),
        "in_the_wild": any(p["in_the_wild"] for p in missing),
        "complete": complete,
        "posts": missing,
    }

    if "--json" in sys.argv:
        print(json.dumps(report, indent=2, ensure_ascii=False))
    elif not report["behind"]:
        print(f"Bro est à jour : Chromium {ours}, comme Chrome stable.")
    else:
        kind = "une nouvelle version majeure" if report["new_major"] else "une mise à jour de la même version"
        print(f"Bro est en retard : Chromium {ours}, Chrome stable est en {latest} ({kind}).")
        if missing:
            least = "" if complete else "au moins "
            print(f"Correctifs de sécurité manquants : {least}{report['security_fixes']}, "
                  f"dont {report['critical']} critique(s), dans {len(missing)} mise(s) à jour de Chrome.")
            if report["in_the_wild"]:
                print("URGENT : au moins une faille est déjà exploitée (« in the wild »).")
            for p in missing:
                print(f"  {p['date']}  {'/'.join(p['versions'])}  {p['fixes']} correctifs  {p['url']}")
        print("Pour mettre à jour : changer CHROMIUM_VERSION, puis scripts/fetch.sh et scripts/patch.sh.")

    if "--notify" in sys.argv and report["behind"]:
        msg = (f"Chrome stable : {latest}. Bro : {ours}. "
               f"{report['security_fixes']} correctifs de sécurité manquants.")
        title = "Bro : faille exploitée, mettre à jour" if report["in_the_wild"] else "Bro : Chromium à mettre à jour"
        subprocess.run(["osascript", "-e",
                        f"display notification {json.dumps(msg)} with title {json.dumps(title)}"], check=False)

    if not report["behind"]:
        return 0
    return 2 if report["in_the_wild"] or report["critical"] else 1


if __name__ == "__main__":
    sys.exit(main())
