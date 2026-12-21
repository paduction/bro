#!/usr/bin/env python3
"""Bro's lightness bench: memory, idle CPU and start-up, against Chrome.

Usage: bench.py --out FILE.md NAME=EXECUTABLE [NAME=EXECUTABLE...]

Each browser runs on a fresh throwaway profile (Arc and Safari cannot, so
they are left out: measuring them would touch the user's own session):

1. start-up, twice (the second, with an existing profile, is the one that
   counts): from launch to a page ready in the first tab;
2. one blank tab, after 20 s: memory of every process of the browser
   (phys_footprint, the figure of macOS's Activity Monitor);
3. CPU while idle: CPU time used by all its processes over 30 s;
4. ten real pages (news, video, shopping...), loaded one by one, then
   30 s: memory again.

The browser is driven through the DevTools protocol (remote debugging port).
Results go to FILE.md (a table) and FILE.json.
"""

import argparse
import datetime
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import urllib.request

PAGES = [
    "https://www.lefigaro.fr/",
    "https://www.lemonde.fr/",
    "https://www.youtube.com/watch?v=jNQXAC9IVRw",
    "https://fr.wikipedia.org/wiki/Navigateur_web",
    "https://github.com/chromium/chromium",
    "https://www.amazon.fr/",
    "https://www.bfmtv.com/",
    "https://www.marmiton.org/",
    "https://www.reddit.com/r/france/",
    "https://www.allocine.fr/",
]
PORT = 9444


def devtools(path, method="GET"):
    request = urllib.request.Request(f"http://127.0.0.1:{PORT}{path}",
                                     method=method)
    with urllib.request.urlopen(request, timeout=5) as response:
        return json.load(response)


def wait_devtools(timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            return devtools("/json/version")
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("DevTools ne répond pas")


def process_tree(root):
    """`root` and all its descendants."""
    table = subprocess.run(["ps", "-A", "-o", "pid=,ppid="],
                           capture_output=True, text=True).stdout
    children = {}
    for line in table.splitlines():
        pid, ppid = map(int, line.split())
        children.setdefault(ppid, []).append(pid)
    pids, todo = [], [root]
    while todo:
        pid = todo.pop()
        pids.append(pid)
        todo.extend(children.get(pid, []))
    return pids


def memory(root):
    """Sum of phys_footprint over the process tree, in bytes."""
    args = ["footprint", "--noCategories", "-f", "bytes"]
    for pid in process_tree(root):
        args += ["-p", str(pid)]
    output = subprocess.run(args, capture_output=True, text=True).stdout
    values = re.findall(r"phys_footprint:\s+(\d+)", output)
    return sum(map(int, values)), len(values)


def cpu_seconds(root):
    """CPU time used so far by each process of the tree, by pid."""
    pids = ",".join(map(str, process_tree(root)))
    output = subprocess.run(["ps", "-o", "pid=,time=", "-p", pids],
                            capture_output=True, text=True).stdout
    times = {}
    for line in output.splitlines():
        pid, value = line.split()
        parts = value.split(":")
        seconds = float(parts[-1])
        minutes = int(parts[-2]) if len(parts) > 1 else 0
        hours = int(parts[-3]) if len(parts) > 2 else 0
        times[int(pid)] = hours * 3600 + minutes * 60 + seconds
    return times


def cpu_used(before, after):
    """CPU time used between two cpu_seconds(): a process that exited in
    between is left out (summing totals made the result negative), one that
    started counts in full."""
    return sum(t - before.get(pid, 0.0) for pid, t in after.items())


def launch(executable, profile, url="about:blank"):
    return subprocess.Popen(
        [executable, f"--user-data-dir={profile}", "--no-first-run",
         "--no-default-browser-check", f"--remote-debugging-port={PORT}",
         "--window-size=1400,900", "--window-position=200,120", url],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def quit_browser(process):
    process.send_signal(signal.SIGTERM)
    try:
        process.wait(timeout=20)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
    time.sleep(2)


def page_ready(timeout):
    """Waits until the first tab exists; returns when it does."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            if any(t["type"] == "page" for t in devtools("/json/list")):
                return
        except OSError:
            pass
        time.sleep(0.02)
    raise RuntimeError("Aucun onglet")


def bench(name, executable):
    print(f"== {name}", flush=True)
    profile = tempfile.mkdtemp(prefix=f"bro-bench-{name}-")
    result = {"name": name, "executable": executable}
    try:
        # Start-up: first run (profile creation), then a normal start.
        for key in ("start_first_s", "start_s"):
            begin = time.monotonic()
            process = launch(executable, profile)
            wait_devtools(60)
            page_ready(60)
            result[key] = round(time.monotonic() - begin, 2)
            print(f"  {key}: {result[key]} s", flush=True)
            if key == "start_first_s":
                time.sleep(5)
                quit_browser(process)

        time.sleep(20)
        used, count = memory(process.pid)
        result["idle_mb"] = round(used / 1e6)
        result["idle_processes"] = count
        print(f"  1 onglet vide : {result['idle_mb']} Mo, "
              f"{result['idle_processes']} processus", flush=True)

        before = cpu_seconds(process.pid)
        time.sleep(30)
        result["idle_cpu_percent"] = round(
            100 * cpu_used(before, cpu_seconds(process.pid)) / 30, 2)
        print(f"  CPU au repos : {result['idle_cpu_percent']} %", flush=True)

        for url in PAGES:
            devtools(f"/json/new?{url}", method="PUT")
            time.sleep(6)
        time.sleep(30)
        used, count = memory(process.pid)
        result["pages_mb"] = round(used / 1e6)
        result["pages_processes"] = count
        print(f"  {len(PAGES)} pages : {result['pages_mb']} Mo, "
              f"{result['pages_processes']} processus", flush=True)
        quit_browser(process)
    finally:
        shutil.rmtree(profile, ignore_errors=True)
    return result


def write(results, out):
    with open(os.path.splitext(out)[0] + ".json", "w") as f:
        json.dump(results, f, indent=1, ensure_ascii=False)
    rows = [
        ("Démarrage (profil existant)", "start_s", "s"),
        ("Premier démarrage (profil neuf)", "start_first_s", "s"),
        ("Mémoire, 1 onglet vide", "idle_mb", "Mo"),
        ("Processus, 1 onglet vide", "idle_processes", ""),
        ("CPU au repos (30 s)", "idle_cpu_percent", "%"),
        (f"Mémoire, {len(PAGES)} pages réelles", "pages_mb", "Mo"),
        (f"Processus, {len(PAGES)} pages réelles", "pages_processes", ""),
    ]
    names = [r["name"] for r in results]
    lines = [
        f"# Banc de légèreté du {datetime.date.today().isoformat()}",
        "",
        "Mesures de `scripts/bench.py` (profil vierge pour chaque navigateur, "
        "mémoire = phys_footprint de tous les processus).",
        "",
        "| Indicateur | " + " | ".join(names) + " |",
        "|---|" + "---|" * len(names),
    ]
    for label, key, unit in rows:
        cells = [f"{r.get(key, '—')} {unit}".strip() for r in results]
        lines.append(f"| {label} | " + " | ".join(cells) + " |")
    lines += ["", "Pages : " + ", ".join(PAGES), ""]
    with open(out, "w") as f:
        f.write("\n".join(lines))


def screen_is_locked():
    """While the session is locked, macOS reports every window occluded:
    tabs never become visible, so their memory is not representative."""
    output = subprocess.run(["ioreg", "-n", "Root", "-d1"],
                            capture_output=True, text=True).stdout
    return re.search(r'"CGSSessionScreenIsLocked"\s*=\s*Yes', output) is not None


def main():
    if screen_is_locked():
        sys.exit("Session verrouillée : les mesures seraient faussées "
                 "(onglets jamais visibles). Relancer avec la session ouverte.")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", required=True)
    parser.add_argument("browsers", nargs="+", metavar="NAME=EXECUTABLE")
    args = parser.parse_args()
    results = []
    for spec in args.browsers:
        name, _, executable = spec.partition("=")
        results.append(bench(name, executable))
    write(results, args.out)
    print(f"Résultats : {args.out}")


if __name__ == "__main__":
    sys.exit(main())
