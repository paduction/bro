#!/usr/bin/env python3
"""A mirror of the filter lists and a test page on this Mac, to try Bro's
list updates from end to end (app/browser/adblock/list_manager.h).

    scripts/adblock-e2e.py LISTS_DIR

LISTS_DIR has a mirror's `manifest.json` and `lists/` (a copy of what
site/static/adblock/update.php makes). It is only read. The mirror served is
the same with a later version and two more rules at the end of the first
list: one blocks a script of the test page, the other hides a block of it.
Both work only once Bro has downloaded, compiled and applied the lists.

It prints the command that starts Bro on it, with a new profile in a
temporary directory, then what Bro asks for. Ctrl-C stops it.

--broken=hash|size|404 makes the mirror fail that way: the page must then
say the rules are not applied, and Bro work as before.
--self-test checks this script, without a browser.
"""

import argparse
import datetime
import hashlib
import http.server
import json
import pathlib
import sys
import tempfile
import threading
import urllib.error
import urllib.request

# Nothing in the real lists has these names.
BLOCKED = "/bro-e2e-only-in-the-mirror.js"
HIDDEN = "bro-e2e-only-in-the-mirror"
USER_BLOCKED = "/bro-e2e-user-rule.js"
USER_HIDDEN = "bro-e2e-user-rule"

PAGE = f"""<!DOCTYPE html>
<meta charset="utf-8">
<title>Bro: ad blocker lists</title>
<style>body {{ font: 15px system-ui; margin: 40px }}</style>
<h1>Ad blocker lists</h1>
<p>Blocked by the mirror's added rule: <b id="network">…</b></p>
<p>Hidden by the mirror's added rule: <b id="cosmetic">…</b></p>
<p>Blocked by « Mes filtres »: <b id="user-network">…</b></p>
<p>Hidden by « Mes filtres »: <b id="user-cosmetic">…</b></p>
<div class="{HIDDEN}">The mirror's rule hides this.</div>
<div class="{USER_HIDDEN}">Your own rule hides this.</div>
<p>For the last two, put in Settings › General › My filters, save, and
reload this page:</p>
<pre>{USER_BLOCKED}
127.0.0.1##.{USER_HIDDEN}</pre>
<script>
const say = (id, yes) => {{
  document.getElementById(id).textContent = yes ? "yes" : "no";
}};
for (const [id, url] of [["network", "{BLOCKED}"],
                         ["user-network", "{USER_BLOCKED}"]]) {{
  const script = document.createElement("script");
  script.onload = () => say(id, false);
  script.onerror = () => say(id, true);
  script.src = url + "?" + Date.now();
  document.head.append(script);
}}
setTimeout(() => {{
  const hidden = (name) =>
      getComputedStyle(document.querySelector("." + name)).display == "none";
  say("cosmetic", hidden("{HIDDEN}"));
  say("user-cosmetic", hidden("{USER_HIDDEN}"));
}}, 1500);
</script>
"""


def build_mirror(source, broken=None):
    """The files to serve: {path: bytes}."""
    manifest = json.loads((source / "manifest.json").read_text())
    files = {}
    for index, item in enumerate(manifest["lists"]):
        path = pathlib.PurePosixPath(item["path"])
        if len(path.parts) != 2 or path.parts[0] != "lists":
            sys.exit(f"unexpected path in the manifest: {path}")
        data = (source / "lists" / path.name).read_bytes()
        if index == 0:
            data += f"\n{BLOCKED}\n127.0.0.1##.{HIDDEN}\n".encode()
        digest = hashlib.sha256(data).hexdigest()
        item["path"] = f"lists/{item['id']}-{digest[:16]}.txt"
        item["size"] = len(data)
        item["sha256"] = digest
        if broken == "hash":
            data = data[:-2] + b"x\n"
        elif broken == "size":
            data += b"! more\n"
        files["/" + item["path"]] = data
    # Later than the lists in the app, whenever it was built.
    now = datetime.datetime.now(datetime.timezone.utc)
    manifest["version"] = now.strftime("%Y.%m.%d.%H%M")
    files["/manifest.json"] = json.dumps(manifest, indent=1).encode()
    return {} if broken == "404" else files


def make_server(files, quiet=False):
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            path = self.path.split("?")[0]
            if path == "/test.html":
                body, kind = PAGE.encode(), "text/html; charset=utf-8"
            elif path in (BLOCKED, USER_BLOCKED):
                body, kind = b"/* loaded */", "text/javascript"
            elif path in files:
                body = files[path]
                kind = ("application/json" if path.endswith(".json")
                        else "text/plain; charset=utf-8")
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):
            if not quiet:
                cookie = " WITH A COOKIE" if self.headers.get("Cookie") else ""
                print(f"  {format % args}{cookie}", flush=True)

    return http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)


def self_test(source):
    def get(url):
        # No proxy: these are addresses of this Mac.
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        with opener.open(url) as answer:
            return answer.read()

    server = make_server(build_mirror(source), quiet=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_port}/"
    manifest = json.loads(get(base + "manifest.json"))
    assert manifest["format"] == 1 and len(manifest["version"]) == 15
    for index, item in enumerate(manifest["lists"]):
        data = get(base + item["path"])
        assert len(data) == item["size"]
        assert hashlib.sha256(data).hexdigest() == item["sha256"]
        assert (BLOCKED.encode() in data) == (index == 0)
    assert HIDDEN.encode() in get(base + "test.html")
    assert get(base + BLOCKED[1:] + "?1")
    try:
        get(base + "lists/none.txt")
        raise AssertionError("no 404")
    except urllib.error.HTTPError as error:
        assert error.code == 404
    server.shutdown()
    server.server_close()

    for broken in ("hash", "size"):
        files = build_mirror(source, broken)
        for item in json.loads(files["/manifest.json"])["lists"]:
            data = files["/" + item["path"]]
            assert hashlib.sha256(data).hexdigest() != item["sha256"]
            assert (len(data) != item["size"]) == (broken == "size")
    assert not build_mirror(source, "404")
    print("ok")


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("lists", type=pathlib.Path, metavar="LISTS_DIR")
    parser.add_argument("--broken", choices=["hash", "size", "404"])
    parser.add_argument("--self-test", action="store_true")
    arguments = parser.parse_args()
    if arguments.self_test:
        self_test(arguments.lists)
        return
    server = make_server(build_mirror(arguments.lists, arguments.broken))
    base = f"http://127.0.0.1:{server.server_port}/"
    profile = tempfile.mkdtemp(prefix="bro-adblock-e2e-")
    print(f"""Start Bro on it (a new profile, not yours):

  Bro.app/Contents/MacOS/Bro --user-data-dir={profile} \\
      --use-mock-keychain --bro-adblock-mirror={base} {base}test.html

The page first says "no" everywhere. The lists are asked for 5 seconds after
the window opens; a few seconds later, reload the page: the first two lines
say "yes". Quit, start again: "yes" at once.

Requests:""", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print()


if __name__ == "__main__":
    main()
