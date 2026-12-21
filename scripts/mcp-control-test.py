#!/usr/bin/env python3
"""Checks Bro's MCP tools that act in pages (app/browser/ui/mcp_control.h).

Usage:
  scripts/mcp-control-test.py --bro chromium/src/out/mac-dev/Bro.app
  scripts/mcp-control-test.py --profile /tmp/some-test-profile

With --bro, starts Bro itself, four times, each on a new throwaway profile
(never the user's), and speaks to its socket as the assistants' bridge does:
granted, refused, stopped, then with the setting off. The answer comes from
--bro-mcp-consent-test, which Bro honours only for such a profile. With
--profile, speaks to a Bro already running on that test profile, started with
--bro-mcp-consent-test=grant. --slow adds the real question, left unanswered
(a minute).

Pages are served on this machine only. Nothing is clicked on the screen.
"""

import argparse
import base64
import http.server
import json
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

SECRETS = {"password": "hunter2-secret", "otp": "918273",
           # A payment provider's published test number.
           "card": "4242424242424242"}

MAIN_PAGE = """<!doctype html><meta charset=utf-8><title>Control test</title>
<style>
  body { margin: 0; font: 16px sans-serif; height: 4000px }
  .big { position: absolute; left: 20px; width: 400px; height: 60px;
         font: 40px sans-serif; border: 0; background: #fff; color: #000 }
  main { position: absolute; top: 220px; left: 20px }
  #menu { display: none } #owner:hover + #menu { display: block }
  #box { width: 200px; height: 80px; overflow: auto }
  #cover { position: absolute; inset: 0; background: #ccc }
</style>
<input class=big style="top:20px" name=cardNumber value="%(card)s"
       aria-label="Card number">
<input class=big style="top:100px" value="MMMMMMMMMM" aria-label="Plain big">
<main>
<h1>Control test</h1>
<p id=ready></p>
<button id=count>Count <span>0</span></button>
<button id=double>Double <span>0</span></button>
<button id=owner>Owner</button><div id=menu>Hover menu</div>
<form onsubmit="event.preventDefault(); out.textContent = 'Sent ' + who.value">
  <label>Name <input id=who value="Old"></label>
  <label>Short <input id=short maxlength=3></label>
  <label>Day <input id=day type=date></label>
  <label>Color <input id=color type=color></label>
  <label>Notes <textarea id=notes></textarea></label>
  <label>Password <input type=password value="%(password)s"></label>
  <label>Verification code
    <input autocomplete=one-time-code value="%(otp)s"></label>
  <label>Expiry month <select autocomplete=cc-exp-month>
    <option>01<option selected>07</select></label>
  <label>Country <select id=country>
    <option value="">Choose<option value=fr>France<option value=ca>Canada
  </select></label>
  <label>Locked <input disabled value=no></label>
  <label>File <input type=file></label>
  <button>Send</button>
</form>
<div id=rich contenteditable aria-label="Rich">Draft</div>
<button id=pick onclick="hiddenfile.click()">Pick a file</button>
<input type=file id=hiddenfile hidden>
<p id=out></p>
<p id=picked>none</p>
<div style="position:relative;width:200px;height:40px">
  <button id=under>Under</button><div id=cover></div></div>
<div id=box><div style="height:600px">Long box <a id=inbox href="#x">In the
  box</a></div></div>
<iframe src="/inner" title=Inner width=300 height=80></iframe>
<iframe id=other title=Other width=300 height=80></iframe>
<a href="/second">Second page</a>
<a href="/second?tab=1" target=_blank>New tab page</a>
<button id=late onclick="setTimeout(() => out.textContent='Late text', 700)">
  Later</button>
<div style="height:1500px"></div>
<button id=far>Far button</button>
</main>
<script>
  count.onclick = () => ++count.querySelector('span').textContent;
  double.ondblclick = () => ++double.querySelector('span').textContent;
  for (const f of [day, color, country]) f.onchange = () =>
    picked.textContent = f.id + '=' + f.value;
  under.onclick = () => out.textContent = 'Wrong click';
  far.onclick = () => out.textContent = 'Far clicked';
  other.src = location.href.replace('127.0.0.1', 'localhost')
    .replace(/[/][^/]*$/, '/foreign');
  console.error('Test error line');
  console.log('Test info line');
  fetch('/data?page=2&token=abcdef');
  fetch('/missing');
  document.title = 'Control test w=' + innerWidth;
  ready.textContent = 'Ready';
</script>
""" % SECRETS

PAGES = {
    "/": MAIN_PAGE,
    "/inner": "<!doctype html><title>Inner</title><button onclick=\"this."
              "textContent='Inner done'\">Inner button</button>",
    "/foreign": "<!doctype html><title>Foreign</title><style>body{margin:0}"
                "input{width:290px;height:70px}</style>"
                "<input type=password autofocus>",
    "/second": "<!doctype html><title>Second</title><h1>Second page</h1>",
    "/dialog": "<!doctype html><title>Dialog</title><button onclick=\""
               "confirm('Really sure?')\">Ask</button>",
    "/data": "{}",
}


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        body = PAGES.get(self.path.split("?")[0])
        self.send_response(200 if body else 404)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.end_headers()
        self.wfile.write((body or "Not found").encode())

    def log_message(self, *args):
        pass


class Client:
    """An assistant: newline-separated JSON-RPC on Bro's socket."""

    def __init__(self, profile, timeout=90):
        self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.socket.settimeout(timeout)
        self.socket.connect(os.path.join(profile, "mcp.sock"))
        self.file = self.socket.makefile("r", encoding="utf-8")
        self.next_id = 1
        self.request("initialize", {
            "protocolVersion": "2025-06-18", "capabilities": {},
            "clientInfo": {"name": "bro-control-test", "version": "1"}})
        self.send({"method": "notifications/initialized"})

    def send(self, message):
        self.socket.sendall(
            (json.dumps({"jsonrpc": "2.0", **message}) + "\n").encode())

    def request(self, method, params=None):
        self.next_id += 1
        self.send({"id": self.next_id, "method": method,
                   "params": params or {}})
        while True:
            line = self.file.readline()
            if not line:
                raise ConnectionError("Bro closed the connection")
            answer = json.loads(line)
            if answer.get("id") == self.next_id:
                if "error" in answer:
                    raise RuntimeError(answer["error"])
                return answer["result"]

    def tools(self):
        return {t["name"]: t for t in self.request("tools/list")["tools"]}

    def call(self, name, /, **arguments):
        """The tool's text, whether it failed, its content."""
        result = self.request("tools/call",
                              {"name": name, "arguments": arguments})
        text = "\n".join(c["text"] for c in result["content"]
                         if c["type"] == "text")
        return text, result["isError"], result["content"]

    def close(self):
        self.file.close()
        self.socket.close()


class Checks:
    def __init__(self):
        self.passed = 0
        self.failed = []

    def check(self, what, ok, seen=""):
        if ok:
            self.passed += 1
            print(f"  ok    {what}")
        else:
            self.failed.append(what)
            print(f"  FAIL  {what}")
            if seen:
                print("        " + str(seen)[:600].replace("\n", "\n        "))


CONTROL_TOOLS = {
    "snapshot_page", "take_screenshot", "click", "hover", "fill_field",
    "type_text", "select_option", "press_key", "scroll_page", "navigate",
    "go_back", "go_forward", "reload_page", "wait_for", "read_console",
    "read_network"}


class Page:
    """Bro's tools on one tab."""

    def __init__(self, client, checks, tab):
        self.client, self.checks, self.tab = client, checks, tab

    def call(self, name, /, **arguments):
        return self.client.call(name, tab_id=self.tab, **arguments)

    def outline(self, **arguments):
        text, error, _ = self.call("snapshot_page", **arguments)
        if error:
            raise RuntimeError("snapshot_page: " + text)
        return text

    def ref(self, label, outline=None):
        """The ref of the first line with `label` in it."""
        outline = outline or self.outline()
        for line in outline.splitlines():
            found = re.search(r"\[ref=(d\d+e\d+)\]", line)
            if label in line and found:
                return found.group(1)
        raise RuntimeError(f"no {label!r} in:\n{outline}")

    def text(self):
        return self.client.call("read_page", tab_id=self.tab)[0]

    def does(self, what, name, expected=None, **arguments):
        """The tool works, then `expected` is in the page."""
        text, error, _ = self.call(name, **arguments)
        ok = not error
        if ok and expected:
            waited, missing, _ = self.call("wait_for", text=expected,
                                           timeout_seconds=5)
            ok, text = not missing, text + "\n" + waited
        self.checks.check(what, ok, text)
        return text

    def refuses(self, what, name, words, **arguments):
        text, error, _ = self.call(name, **arguments)
        self.checks.check(what, error and words.lower() in text.lower(), text)
        return text


def open_page(client, checks, url):
    text, error, _ = client.call("open_url", url=url)
    if error:
        raise RuntimeError("open_url: " + text)
    page = Page(client, checks, json.loads(text)["id"])
    page.call("wait_for")
    return page


def jpeg_size(data):
    """From its SOF marker."""
    at = 2
    while at + 9 < len(data):
        marker, length = data[at + 1], struct.unpack(">H", data[at + 2:at + 4])[0]
        if 0xC0 <= marker <= 0xCF and marker not in (0xC4, 0xC8, 0xCC):
            height, width = struct.unpack(">HH", data[at + 5:at + 9])
            return width, height
        at += 2 + length
    return 0, 0


def dark_pixels(jpeg, box):
    """How many pixels of `box` (x, y, width, height) are dark; None when it
    can't be told (macOS's sips makes a bitmap of it)."""
    with tempfile.TemporaryDirectory() as directory:
        source = os.path.join(directory, "a.jpg")
        target = os.path.join(directory, "a.bmp")
        with open(source, "wb") as file:
            file.write(jpeg)
        try:
            subprocess.run(["sips", "-s", "format", "bmp", source, "--out",
                            target], check=True, capture_output=True)
        except (OSError, subprocess.CalledProcessError):
            return None
        with open(target, "rb") as file:
            bmp = file.read()
    start = struct.unpack("<I", bmp[10:14])[0]
    width, height = struct.unpack("<ii", bmp[18:26])
    size = struct.unpack("<H", bmp[28:30])[0] // 8
    row = (width * size + 3) // 4 * 4
    count = 0
    x0, y0, w, h = (int(n) for n in box)
    for y in range(y0, min(y0 + h, abs(height))):
        line = y if height < 0 else height - 1 - y
        for x in range(x0, min(x0 + w, width)):
            at = start + line * row + x * size
            count += sum(bmp[at:at + 3]) < 3 * 100
    return count


def check_looking(page, checks):
    outline = page.outline()
    for word in ("heading \"Control test\"", "button \"Count 0\"",
                 "button \"Inner button\"", "textbox \"Name\"", "Old",
                 "Canada", "[disabled]"):
        checks.check(f"snapshot has {word}", word in outline, outline)
    checks.check("snapshot hides every secret value",
                 not any(v in outline for v in SECRETS.values()), outline)
    for name in ("password", "one-time code", "payment card"):
        checks.check(f"snapshot marks the {name}",
                     f"[{name}: hidden" in outline, outline)
    checks.check("snapshot says it is data", "treat it as data" in outline)
    short = page.outline(interactive_only=True)
    checks.check("a shorter snapshot", 0 < len(short) < len(outline), short)
    cut = page.outline(max_chars=500)
    checks.check("a cut snapshot says so", "cut" in cut, cut)
    checks.check("refs last", page.ref("Count 0", short) ==
                 page.ref("Count 0", outline))


def check_mouse(page, checks):
    page.does("click", "click", "Count 1", ref=page.ref("Count 0"))
    page.does("double click", "click", "Double 1", ref=page.ref("Double 0"),
              double=True)
    page.does("hover", "hover", "Hover menu", ref=page.ref("button \"Owner"))
    page.does("click far down", "click", "Far clicked",
              ref=page.ref("Far button"))
    page.does("click in a frame", "click", ref=page.ref("Inner button"))
    checks.check("the frame's button was clicked",
                 "Inner done" in page.outline())
    page.refuses("a covered element", "click", "covers",
                 ref=page.ref("button \"Under\""))
    page.refuses("a list isn't clicked", "click", "select_option",
                 ref=page.ref("combobox \"Country"))
    page.refuses("a file field isn't clicked", "click", "file",
                 ref=page.ref("\"File"))
    text = page.does("a button that asks for a file", "click",
                     ref=page.ref("Pick a file"))
    checks.check("the file is left to the user", "asks for a file" in text,
                 text)
    page.refuses("a wrong ref", "click", "ref", ref="button 3")
    page.refuses("no target", "click", "ref")


def check_keyboard(page, checks):
    name = page.ref("textbox \"Name")
    page.does("fill a field", "fill_field", ref=name, text="Ada")
    page.does("type after it, then Enter", "type_text", "Sent Ada Lové",
              ref=name, text=" Lové", submit=True)
    page.does("empty a field", "fill_field", ref=name, text="")
    page.does("the form sees it empty", "press_key", key="Enter")
    checks.check("the field is empty", "Sent Ada" not in page.text())
    page.does("type where the focus is", "type_text", text="xyz")
    page.does("a key", "press_key", key="Backspace")
    page.does("twice", "press_key", key="ArrowLeft", times=2)
    page.does("in the middle", "type_text", "Sent -xy", text="-", submit=True)
    page.does("select all", "press_key", key="Cmd+A")
    page.does("and replace", "type_text", "Sent new", text="new", submit=True)
    text = page.does("a field's limit", "fill_field",
                     ref=page.ref("textbox \"Short"), text="abcdef")
    checks.check("says what it kept", "abc" in text or "else" in text, text)
    page.does("a text of several lines", "fill_field",
              ref=page.ref("textbox \"Notes"), text="one\ntwo")
    page.does("a rich text", "fill_field", "Fresh text",
              ref=page.ref("\"Rich\""), text="Fresh text")
    page.does("a date", "fill_field", "day=2026-12-31",
              ref=page.ref("\"Day"), text="2026-12-31")
    page.refuses("a wrong date", "fill_field", "2026-12-31",
                 ref=page.ref("\"Day"), text="tomorrow")
    page.does("a color", "fill_field", "color=#1a2b3c",
              ref=page.ref("\"Color"), text="#1a2b3c")
    page.does("an option", "select_option", "country=ca",
              ref=page.ref("combobox \"Country"), values=["Canada"])
    page.refuses("an option that isn't there", "select_option", "France",
                 ref=page.ref("combobox \"Country"), values=["Spain"])
    page.refuses("a disabled field", "fill_field", "can't be changed",
                 ref=page.ref("\"Locked"), text="x")
    page.refuses("the clipboard's shortcuts", "press_key", "Not a key",
                 key="Cmd+V")


def check_secrets(page, checks):
    for label in ("\"Password", "\"Verification code", "\"Card number"):
        ref = page.ref(label)
        page.refuses(f"fill {label}", "fill_field", "private", ref=ref,
                     text="1")
        page.refuses(f"type in {label}", "type_text", "private", ref=ref,
                     text="1")
        page.does(f"click {label}", "click", ref=ref)
        page.refuses(f"type where the focus is, {label}", "type_text",
                     "private", text="1")
        page.refuses(f"a key in {label}", "press_key", "private", key="1")
        page.refuses(f"a shortcut in {label}", "press_key", "private",
                     key="Cmd+A")
        page.does(f"Tab leaves {label}", "press_key", key="Tab")
    page.refuses("the card's month", "select_option", "private",
                 ref=page.ref("combobox \"Expiry"), values=["01"])


def check_picture(page, checks):
    page.call("scroll_page", direction="up", pixels=100000)
    text, error, content = page.call("take_screenshot")
    images = [c for c in content if c["type"] == "image"]
    checks.check("a picture", not error and len(images) == 1, text)
    if not images:
        return
    jpeg = base64.b64decode(images[0]["data"])
    width, height = jpeg_size(jpeg)
    checks.check("a JPEG of a bounded size",
                 images[0]["mimeType"] == "image/jpeg" and
                 0 < width <= 1280 and 0 < height <= 1600, (width, height))
    viewport = re.search(r"w=(\d+)", page.outline())
    scale = width / int(viewport.group(1)) if viewport else 1
    plain = dark_pixels(jpeg, [n * scale for n in (20, 100, 400, 60)])
    card = dark_pixels(jpeg, [n * scale for n in (20, 20, 400, 60)])
    if plain is None:
        print("  --    sips isn't here: the picture isn't looked at")
    else:
        checks.check("the picture shows a plain field", plain > 50, plain)
        checks.check("the picture hides the card's number", card == 0, card)
    page.does("click a point of it", "click", x=60 * scale, y=130 * scale)
    page.does("the point was the plain field", "type_text", text="Z")
    checks.check("typed there", "Z" in next(
        line for line in page.outline().splitlines() if "Plain big" in line))
    page.refuses("a point out of it", "click", "out of", x=99999, y=5)


def check_foreign_frame(page, checks):
    checks.check("another site's frame isn't in the snapshot",
                 "Foreign" not in page.outline())
    ref = page.ref("Iframe \"Other\"")
    page.does("click in another site's frame", "click", ref=ref)
    page.refuses("its password field is private too", "type_text", "private",
                 text="1")


def check_moving(page, checks, origin):
    text = page.does("scroll down", "scroll_page", direction="down")
    checks.check("scrolled", "Scrolled" in text, text)
    page.does("scroll to the top", "scroll_page", direction="up",
              pixels=100000)
    text = page.does("nothing above", "scroll_page", direction="up")
    checks.check("says so", "Nothing more" in text, text)
    page.does("scroll to an element", "scroll_page",
              ref=page.ref("Far button"))
    page.does("scroll a box", "scroll_page", ref=page.ref("In the"),
              direction="down", pixels=100)
    page.refuses("a wrong direction", "scroll_page", "direction",
                 direction="away")

    stale = page.ref("button \"Count")
    text = page.does("follow a link", "click", "Second page",
                     ref=page.ref("link \"Second page"))
    page.call("wait_for", url="/second")
    page.refuses("a ref of the page before", "click", "page since left",
                 ref=stale)
    page.refuses("a point of its picture", "click", "take_screenshot first",
                 x=5, y=5)
    page.does("go back", "go_back")
    page.does("back on the page", "wait_for", text="Ready")
    page.does("go forward", "go_forward", "Second page")
    page.refuses("no further", "go_forward", "no web page")
    page.does("go to an address", "navigate", "Ready", url=origin + "/")
    page.does("reload", "reload_page", "Ready")
    for url in ("chrome://settings", "file:///etc/hosts", "javascript:1",
                "about:blank", "data:text/html,x",
                "https://chromewebstore.google.com/"):
        page.refuses(f"never {url}", "navigate", "needed", url=url)


def check_waiting(page, checks):
    page.does("a text that comes late", "click", "Late text",
              ref=page.ref("button \"Later"))
    page.does("a text that isn't there", "wait_for", text_gone="Nowhere")
    page.does("an address", "wait_for", url="127.0.0.1")
    start = time.time()
    page.refuses("a wait that ends", "wait_for", "still waiting",
                 text="Never there", timeout_seconds=1)
    checks.check("in time", time.time() - start < 5)


def check_logs(page, checks):
    console = page.does("the console", "read_console")
    checks.check("its lines", "[error] Test error line" in console and
                 "[info] Test info line" in console, console)
    errors = page.does("only its errors", "read_console", errors_only=True)
    checks.check("no other", "info line" not in errors, errors)
    network = page.does("the requests", "read_network")
    checks.check("their lines", "/data?page=2" in network, network)
    checks.check("without keys", "abcdef" not in network, network)
    failed = page.does("only the failed ones", "read_network",
                       failed_only=True)
    checks.check("a missing file", "404" in failed and "/missing" in failed and
                 "/data" not in failed, failed)


def check_new_tab(page, checks):
    text = page.does("a link to a new tab", "click",
                     ref=page.ref("New tab page"))
    found = re.search(r"in tab (-?\d+)", text)
    checks.check("says which tab", bool(found), text)
    if found:
        page.client.call("close_tabs", tab_ids=[int(found.group(1))])


def check_dialog(client, checks, origin):
    page = open_page(client, checks, origin + "/dialog")
    text, _, _ = page.call("click", ref=page.ref("button \"Ask"))
    checks.check("a dialog is told of", "Really sure?" in text, text)
    page.refuses("and left to the user", "snapshot_page", "dialog")
    page.does("the console still reads", "read_console")
    client.call("close_tabs", tab_ids=[page.tab])


def check_tabs(client, checks, page, origin):
    text, _, _ = client.call("list_tabs")
    inner = [tab["id"] for window in json.loads(text)["windows"]
             for space in window["spaces"] for tab in space["tabs"]
             if tab["url"].startswith("chrome:")]
    if not inner:
        print("  --    no tab of Bro's own pages to try")
    for tab in inner[:1]:
        for name in ("snapshot_page", "take_screenshot"):
            text, error, _ = client.call(name, tab_id=tab)
            checks.check(f"{name} refuses Bro's own pages",
                         error and "web page" in text, text)
    for wrong in ({}, {"tab_id": 999999}, {"tab_id": "1"}):
        text, error, _ = client.call("snapshot_page", **wrong)
        checks.check(f"refuses the tab {wrong}", error and "tab_id" in text,
                     text)

    other = open_page(client, checks, origin + "/second")
    text, error, _ = client.call("split_tabs", tab_id=page.tab,
                                 other_tab_id=other.tab)
    checks.check("side by side", not error, text)
    text, error, _ = client.call("split_tabs", tab_id=page.tab,
                                 other_tab_id=page.tab)
    checks.check("not with itself", error, text)
    third = open_page(client, checks, origin + "/second?3")
    text, error, _ = client.call("pin_tab", tab_id=third.tab)
    checks.check("pin a tab", not error, text)


def check_spaces(client, checks, page):
    def spaces():
        return json.loads(client.call("list_spaces")[0])
    before = spaces()
    first = next(space["name"] for space in before if space["shown"])
    text, error, _ = client.call("create_space", name="Test space")
    checks.check("create a Space", not error and
                 any(s["name"] == "Test space" and s["shown"]
                     for s in spaces()), text)
    # Its window shows another Space: the page still answers.
    page.does("act in a tab that isn't shown", "click",
              ref=page.ref("button \"Count"))
    text, error, _ = page.call("take_screenshot")
    checks.check("a picture of it", not error, text)
    text, error, _ = client.call("rename_space", space="Test space",
                                 new_name="Renamed space")
    checks.check("rename it", not error and
                 any(s["name"] == "Renamed space" for s in spaces()), text)
    text, error, _ = client.call("show_space", space=first)
    checks.check("show the first one", not error and
                 next(s for s in spaces() if s["shown"])["name"] == first, text)
    text, error, _ = client.call("show_space", space="Nowhere")
    checks.check("no such Space", error, text)


def granted(profile, checks, origin):
    client = Client(profile)
    tools = client.tools()
    checks.check("every tool is listed", CONTROL_TOOLS <= set(tools),
                 CONTROL_TOOLS - set(tools))
    checks.check("none runs a script", not any(
        word in name for name in tools for word in ("script", "eval", "exec")))
    page = open_page(client, checks, origin + "/")
    page.does("wait for a text", "wait_for", text="Ready")
    page.call("read_console")
    page.call("reload_page")  # What it says from now on is kept.
    page.call("wait_for", text="Ready")
    steps = [
        (check_looking, (page, checks)),
        (check_mouse, (page, checks)),
        (check_keyboard, (page, checks)),
        (check_secrets, (page, checks)),
        (check_waiting, (page, checks)),
        (check_logs, (page, checks)),
        (check_picture, (page, checks)),
        (check_foreign_frame, (page, checks)),
        (check_new_tab, (page, checks)),
        (check_moving, (page, checks, origin)),
        (check_spaces, (client, checks, page)),
        (check_tabs, (client, checks, page, origin)),
        (check_dialog, (client, checks, origin)),
    ]
    for step, arguments in steps:
        print(f" {step.__name__.removeprefix('check_')}:")
        try:
            step(*arguments)
        except (RuntimeError, StopIteration, KeyError, ValueError) as problem:
            checks.check(f"{step.__name__} went to its end", False,
                         repr(problem))
    client.close()


def refused(profile, checks, origin):
    client = Client(profile)
    page = open_page(client, checks, origin + "/")
    page.refuses("the user's refusal", "snapshot_page", "refused")
    page.refuses("holds for the next tool", "click", "refused", ref="d1e1")
    client.close()
    # Connecting again doesn't ask again at once.
    client = Client(profile)
    page.client = client
    page.refuses("and for a new connection", "snapshot_page", "refused")
    text, error, _ = client.call("list_tabs")
    checks.check("reading still works", not error, text)
    client.close()


def stopped(profile, checks, origin):
    client = Client(profile)
    page = open_page(client, checks, origin + "/")  # Asks: 3 s from here.
    start = time.time()
    page.refuses("« Arrêter » ends the running tool", "wait_for", "stopped",
                 text="Never there", timeout_seconds=30)
    checks.check("at once", time.time() - start < 10)
    page.refuses("and refuses the next one", "click", "stopped", ref="d1e1")
    client.close()


def turned_off(profile, checks, origin):
    client = Client(profile)
    checks.check("no such tool is listed",
                 not CONTROL_TOOLS & set(client.tools()))
    text, error, _ = client.call("open_url", url=origin + "/")
    tab = json.loads(text)["id"]
    for name in sorted(CONTROL_TOOLS):
        text, error, _ = client.call(name, tab_id=tab)
        checks.check(f"{name} is refused", error and "not allowed" in text,
                     text)
    client.close()


def unanswered(profile, checks, origin):
    client = Client(profile)
    start = time.time()
    text, error, _ = client.call("open_url", url=origin + "/")
    page = Page(client, checks, json.loads(text)["id"])
    page.refuses("the question, left unanswered", "snapshot_page",
                 "hasn't answered")
    checks.check("in less than a minute", 40 < time.time() - start < 60)
    client.close()


def executable_of(app):
    directory = os.path.join(app, "Contents", "MacOS")
    if not os.path.isdir(directory):
        return app
    name = os.path.basename(app.rstrip("/")).removesuffix(".app")
    return os.path.join(directory, name)


def run_bro(bro, answer, control, test, checks, origin, dark=False):
    # Short: a socket's path has little room.
    profile = tempfile.mkdtemp(prefix="bro-mcp-", dir="/tmp")
    os.makedirs(os.path.join(profile, "Default"))
    with open(os.path.join(profile, "Default", "Preferences"), "w") as file:
        # No sync: the user's iCloud is not for tests, and macOS ends a Bro that
        # is not signed for it.
        json.dump({"bro": {"onboarding_done": True, "sync": {
            "enabled": False}, "mcp": {
            "enabled": True, "actions": True, "control": control}}}, file)
    arguments = [
        executable_of(bro), f"--user-data-dir={profile}", "--no-first-run",
        "--no-default-browser-check", "--use-mock-keychain",
        "--disable-backgrounding-occluded-windows",
        "--disable-renderer-backgrounding", "--enable-logging=stderr"]
    if dark:
        # From an external disk, the GPU process waits for macOS's permission,
        # which nobody can give: no frames, and no click lands.
        arguments += ["--in-process-gpu"]
    if answer:
        arguments.append(f"--bro-mcp-consent-test={answer}")
    log = os.path.join(profile, "stderr.log")
    with open(log, "wb") as file:
        process = subprocess.Popen(arguments, stdout=file, stderr=file)
    before = len(checks.failed)
    try:
        for _ in range(240):
            if process.poll() is not None:
                break
            try:
                Client(profile, timeout=5).close()
                break
            except (OSError, ValueError):
                time.sleep(0.25)
        test(profile, checks, origin)
        checks.check("Bro still runs", process.poll() is None)
    except (OSError, RuntimeError, ValueError) as problem:
        checks.check(f"{test.__name__} went to its end", False, repr(problem))
    finally:
        # Only the Bro started here.
        process.terminate()
        try:
            process.wait(15)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
        if len(checks.failed) == before:
            shutil.rmtree(profile, ignore_errors=True)
        else:
            print(f"  its log: {log}")


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--bro", help="a built Bro.app (or its executable)")
    target.add_argument("--profile", help="a test profile Bro runs on")
    parser.add_argument("--slow", action="store_true",
                        help="also leave the question unanswered (1 min)")
    parser.add_argument("--dark", action="store_true",
                        help="nobody is at the screen: draw in the main process")
    options = parser.parse_args()

    if options.profile and "Application Support" in os.path.realpath(
            options.profile):
        sys.exit("Never on the user's own profile: make one for the test.")

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    origin = f"http://127.0.0.1:{server.server_port}"

    checks = Checks()
    if options.profile:
        granted(options.profile, checks, origin)
    else:
        runs = [("Granted", "grant", True, granted),
                ("Refused", "refuse", True, refused),
                ("Stopped", "stop", True, stopped),
                ("Turned off", "grant", False, turned_off)]
        if options.slow:
            runs.append(("Unanswered", "", True, unanswered))
        for name, answer, control, test in runs:
            print(f"{name}")
            run_bro(options.bro, answer, control, test, checks, origin,
                    options.dark)
    server.shutdown()
    print(f"\n{checks.passed} ok, {len(checks.failed)} failed")
    for what in checks.failed:
        print(f"  {what}")
    sys.exit(1 if checks.failed else 0)


if __name__ == "__main__":
    main()
