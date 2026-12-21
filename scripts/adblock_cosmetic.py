#!/usr/bin/env python3
"""Compiles the cosmetic part of the filter lists for Bro's page agent.

Usage: adblock_cosmetic.py OUTPUT LIST [LIST...]

Keeps what Chromium's subresource filter cannot do: element hiding
(`##selector`, `domain##selector`, exceptions `#@#`), the $elemhide and
$generichide exceptions, and scriptlets (`domain##+js(name, args)`) that Bro
implements itself (app/adblock/scriptlets.js). Procedural
filters (#?#, ABP snippets, uBO-only pseudo-classes) are skipped.

The output is read in place from the memory-mapped resource pack by every
renderer (bro::adblock::CosmeticRules), so it is laid out for binary search:

  "BROC" u32 version
  u32 always_off  u32 always_len      generic selectors without class or id
  u32 generic_count  u32 generic_off  entries (key, selectors), sorted by key
  u32 domain_count   u32 domain_off   entries (domain, hide, unhide,
                                      scriptlets, flags), sorted by domain
  blob

A key is ".class" or "#id": a generic selector is only injected in pages
where that class or id exists. Lists are "\\n"-separated; a scriptlet is
"name\\targ\\targ". Strings are (u32 offset, u32 length) into the blob.
"""

import re
import struct
import sys

VERSION = 1
FLAG_NO_COSMETIC = 1  # $elemhide: no element hiding at all on the domain.
FLAG_NO_GENERIC = 2   # $generichide: domain rules only.

# Scriptlets implemented by scriptlets.js (uBO names and aliases).
SCRIPTLETS = {
    "set": "set-constant",
    "set-constant": "set-constant",
    "json-prune": "json-prune",
    "aopr": "abort-on-property-read",
    "abort-on-property-read": "abort-on-property-read",
    "aopw": "abort-on-property-write",
    "abort-on-property-write": "abort-on-property-write",
    "bro-youtube": "bro-youtube",
}

# Pseudo-classes Blink does not know: such rules would be dropped anyway.
UNSUPPORTED = re.compile(
    r":(-abp-|has-text|contains|xpath|upward|remove|style|matches-css|"
    r"min-text-length|watch-attr|matches-path|matches-attr|matches-prop|"
    r"others|if|if-not|nth-ancestor|properties)")


def split_domains(text):
    """'a.com,~b.a.com' -> (['a.com'], ['b.a.com'])."""
    include, exclude = [], []
    for domain in text.split(","):
        domain = domain.strip().lower()
        if not domain:
            continue
        if domain.startswith("~"):
            exclude.append(domain[1:])
        else:
            include.append(domain)
    return include, exclude


def selector_key(selector):
    """A class or id that must be in the page for `selector` to match."""
    # Tokens inside attribute selectors or pseudo-class arguments are not
    # required (:not(.x)); drop them first.
    text = re.sub(r"\[[^\]]*\]", "", selector)
    while True:
        stripped = re.sub(r"\([^()]*\)", "", text)
        if stripped == text:
            break
        text = stripped
    match = re.search(r"([.#])((?:[A-Za-z_]|-[A-Za-z_-]|\\.)(?:[\w-]|\\.)*)",
                      text)
    if not match:
        return None
    name = match.group(2).replace("\\", "")
    return match.group(1) + name


def parse_scriptlet(body):
    """'name, a, b\\, c' -> ['name', 'a', 'b, c'], or None if unknown."""
    args, current, escaped = [], "", False
    for char in body:
        if escaped:
            current += char
            escaped = False
        elif char == "\\":
            escaped = True
        elif char == ",":
            args.append(current.strip())
            current = ""
        else:
            current += char
    args.append(current.strip())
    args = [arg[1:-1] if len(arg) > 1 and arg[0] == arg[-1] and arg[0] in "'\""
            else arg for arg in args]
    name = SCRIPTLETS.get(args[0].removesuffix(".js"))
    if not name or any("\t" in arg or "\n" in arg for arg in args):
        return None
    return [name] + args[1:]


class Rules:
    def __init__(self):
        self.generic = {}          # selector -> key (or None)
        self.generic_unhide = set()
        self.domains = {}          # domain -> dict(hide, unhide, js, flags)

    def domain(self, name):
        return self.domains.setdefault(
            name, {"hide": [], "unhide": [], "js": [], "flags": 0})

    def add_line(self, line):
        line = line.strip()
        if not line or line[0] in "![":
            return
        # Network exceptions that turn cosmetic filtering off.
        if line.startswith("@@") and "$" in line:
            pattern, _, options = line[2:].rpartition("$")
            options = set(options.split(","))
            flag = 0
            if options & {"elemhide", "ehide"}:
                flag |= FLAG_NO_COSMETIC
            if options & {"generichide", "ghide"}:
                flag |= FLAG_NO_GENERIC
            match = re.fullmatch(r"\|\|([a-z0-9.-]+)\^?", pattern)
            if flag and match:
                self.domain(match.group(1))["flags"] |= flag
            return
        for separator in ("#@#", "##"):
            if separator in line:
                domains, _, body = line.partition(separator)
                break
        else:
            return
        if "#?#" in line or "#$#" in line or body.startswith("^"):
            return
        include, exclude = split_domains(domains)
        unhide = separator == "#@#"

        if body.startswith("+js(") and body.endswith(")"):
            scriptlet = None if unhide else parse_scriptlet(body[4:-1])
            if scriptlet:
                for domain in include:
                    self.domain(domain)["js"].append("\t".join(scriptlet))
            return
        selector = body.strip()
        if not selector or "\n" in selector or UNSUPPORTED.search(selector):
            return

        if unhide:
            if include:
                for domain in include:
                    self.domain(domain)["unhide"].append(selector)
            else:
                self.generic_unhide.add(selector)
            return
        if include:
            for domain in include:
                self.domain(domain)["hide"].append(selector)
            for domain in exclude:
                self.domain(domain)["unhide"].append(selector)
        else:
            # Generic, maybe except on some domains.
            self.generic[selector] = selector_key(selector)
            for domain in exclude:
                self.domain(domain)["unhide"].append(selector)


def build(rules):
    blob = bytearray()
    cache = {}

    def string(text):
        data = text.encode("utf-8")
        if data not in cache:
            cache[data] = (len(blob), len(data))
            blob.extend(data)
        return cache[data]

    def join(items):
        return "\n".join(dict.fromkeys(items))  # Ordered, no duplicates.

    always, by_key = [], {}
    for selector, key in rules.generic.items():
        if selector in rules.generic_unhide:
            continue
        if key is None:
            always.append(selector)
        else:
            by_key.setdefault(key, []).append(selector)

    always_ref = string(join(always))
    generic = sorted((key.encode("utf-8"), string(key), string(join(sels)))
                     for key, sels in by_key.items())
    domains = sorted(
        (name.encode("utf-8"), string(name), string(join(d["hide"])),
         string(join(d["unhide"])), string(join(d["js"])), d["flags"])
        for name, d in rules.domains.items())

    header_size = 4 + 4 + 8 + 8 + 8
    generic_off = header_size
    domain_off = generic_off + len(generic) * 16
    blob_off = domain_off + len(domains) * 36

    def ref(r):
        return struct.pack("<II", blob_off + r[0], r[1])

    out = bytearray(b"BROC")
    out += struct.pack("<I", VERSION)
    out += ref(always_ref)
    out += struct.pack("<II", len(generic), generic_off)
    out += struct.pack("<II", len(domains), domain_off)
    for _, key, value in generic:
        out += ref(key) + ref(value)
    for _, name, hide, unhide, js, flags in domains:
        out += ref(name) + ref(hide) + ref(unhide) + ref(js)
        out += struct.pack("<I", flags)
    assert len(out) == blob_off
    out += blob
    return out, len(always), len(generic), len(domains)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    rules = Rules()
    for path in sys.argv[2:]:
        with open(path, encoding="utf-8", errors="replace") as lines:
            for line in lines:
                rules.add_line(line)
    data, always, generic, domains = build(rules)
    with open(sys.argv[1], "wb") as out:
        out.write(data)
    print(f"{always} sélecteurs génériques sans clé, {generic} clés, "
          f"{domains} domaines, {len(data) // 1024} Kio")


if __name__ == "__main__":
    main()
