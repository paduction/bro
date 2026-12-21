#!/usr/bin/env python3
"""Makes a made-up home folder with made-up browsers in it, to try Bro's
"Importer" without reading anyone's real data:

  scripts/fake-browsers.py /tmp/faux-mac
  Bro.app/Contents/MacOS/Bro --user-data-dir=/tmp/bro-neuf \\
      --bro-import-root=/tmp/faux-mac

With --bro-import-root, Bro never asks the real keychain: the browsers' test
secrets are in DIR/keychain.json (null: as if the user had refused).

Writes only in DIR, which must be new, empty, or made by this script. With
--gros after DIR, Chrome's history has 300,000 visits.
"""

import base64
import hashlib
import hmac
import json
import os
import pathlib
import plistlib
import shutil
import sqlite3
import struct
import subprocess
import sys
import time
import zipfile

MARKER = ".bro-faux-mac"
# The browsers' test secrets; Brave's is refused.
KEYCHAIN = {
    "Arc Safe Storage": "secret-de-test-arc",
    "Chrome Safe Storage": "secret-de-test-chrome",
    "Brave Safe Storage": None,
}
NOW = time.time()
DAY = 86400
WINDOWS_EPOCH = 11644473600  # 1601 to 1970, in seconds.
APPLE_EPOCH = 978307200  # 1970 to 2001.


def chromium_time(seconds):
    return int((seconds + WINDOWS_EPOCH) * 1_000_000)


def encrypt(secret, plain):
    """As components/os_crypt on macOS: "v10", AES-128-CBC."""
    key = hashlib.pbkdf2_hmac("sha1", secret.encode(), b"saltysalt", 1003, 16)
    out = subprocess.run(
        ["/usr/bin/openssl", "enc", "-aes-128-cbc", "-K", key.hex(), "-iv",
         "20" * 16],
        input=plain, capture_output=True, check=True).stdout
    return b"v10" + out


def openssl(cipher, key, iv, plain):
    return subprocess.run(
        ["/usr/bin/openssl", "enc", f"-{cipher}", "-K", key.hex(), "-iv",
         iv.hex()], input=plain, capture_output=True, check=True).stdout


def der(tag, *parts):
    content = b"".join(parts)
    size = len(content)
    if size < 128:
        return bytes([tag, size]) + content
    length = size.to_bytes((size.bit_length() + 7) // 8, "big")
    return bytes([tag, 0x80 | len(length)]) + length + content


def der_sequence(*parts):
    return der(0x30, *parts)


def der_octets(data):
    return der(0x04, data)


def der_integer(value):
    return der(0x02, value.to_bytes(value.bit_length() // 8 + 1, "big"))


def der_id(dotted):
    first, second, *rest = map(int, dotted.split("."))
    out = bytearray([first * 40 + second])
    for number in rest:
        group = [number & 0x7F]
        while number := number >> 7:
            group.append(number & 0x7F | 0x80)
        out += bytes(reversed(group))
    return der(0x06, bytes(out))


AES_256_CBC = der_id("2.16.840.1.101.3.4.1.42")
DES_EDE3_CBC = der_id("1.2.840.113549.3.7")


class Nss:
    """The passwords' keys of a Firefox profile, as NSS keeps them (key4.db).
    `old`: before Firefox 72, 3DES with PKCS #12's derivation; else PBES2
    with AES-256. `random`: where the salts and keys come from."""

    def __init__(self, primary_password="", old=False, random=os.urandom):
        self.password = primary_password.encode()
        self.old = old
        self.random = random
        self.global_salt = random(20)
        # What encrypts the passwords: 3DES, and AES since Firefox 144.
        self.keys = {
            "3des": (bytes([0xF8] + [0] * 14 + [1]), random(24)),
            "aes": (random(16), random(32))}

    def wrap(self, plain):
        """`plain` encrypted with the primary password."""
        if self.old:
            salt = self.random(20)
            hashed = hashlib.sha1(hashlib.sha1(
                self.global_salt + self.password).digest() + salt).digest()
            mac = lambda data: hmac.digest(hashed, data, "sha1")
            derived = mac(salt + salt) + mac(mac(salt) + salt)
            return der_sequence(
                der_sequence(der_id("1.2.840.113549.1.12.5.1.3"),
                             der_sequence(der_octets(salt), der_integer(1))),
                der_octets(openssl("des-ede3-cbc", derived[:24],
                                   derived[-8:], plain)))
        salt = self.random(32)
        written_iv = self.random(14)
        key = hashlib.pbkdf2_hmac(
            "sha256", hashlib.sha1(self.global_salt + self.password).digest(),
            salt, 10000, 32)
        # NSS takes the IV with the 2 bytes before it in the file.
        data = openssl("aes-256-cbc", key, b"\x04\x0e" + written_iv, plain)
        return der_sequence(
            der_sequence(
                der_id("1.2.840.113549.1.5.13"),
                der_sequence(
                    der_sequence(
                        der_id("1.2.840.113549.1.5.12"),
                        der_sequence(
                            der_octets(salt), der_integer(10000),
                            der_integer(32),
                            der_sequence(der_id("1.2.840.113549.2.9")))),
                    der_sequence(AES_256_CBC, der_octets(written_iv)))),
            der_octets(data))

    def encrypt(self, text, key="aes"):
        """A user name or a password, as in logins.json."""
        key_id, secret = self.keys[key]
        aes = key == "aes"
        iv = self.random(16 if aes else 8)
        data = openssl("aes-256-cbc" if aes else "des-ede3-cbc", secret, iv,
                       text.encode())
        return base64.b64encode(der_sequence(
            der_octets(key_id),
            der_sequence(AES_256_CBC if aes else DES_EDE3_CBC, der_octets(iv)),
            der_octets(data))).decode()

    def write(self, path):
        database(path, """
            CREATE TABLE metaData(id PRIMARY KEY UNIQUE ON CONFLICT REPLACE,
                item1, item2);
            CREATE TABLE nssPrivate(id PRIMARY KEY UNIQUE ON CONFLICT ABORT,
                a0, a11, a102);""", {
            "metaData": [("password", self.global_salt,
                          self.wrap(b"password-check"))],
            "nssPrivate": [(n, b"\0\0\0\4", self.wrap(secret), key_id)
                           for n, (key_id, secret)
                           in enumerate(self.keys.values(), 1)]})


def mozilla_logins(profile, nss, logins):
    """`logins`: (site, user name, password, key, realm)."""
    entries = []
    now = int(NOW * 1000)
    for n, (site, name, password, key, realm) in enumerate(logins, 1):
        entries.append({
            "id": n, "hostname": site, "httpRealm": realm,
            "formSubmitURL": None if realm else site,
            "usernameField": "user", "passwordField": "pass",
            "encryptedUsername": nss.encrypt(name, key),
            "encryptedPassword": nss.encrypt(password, key),
            "guid": f"{{{n}}}", "encType": 1, "timeCreated": now - 10**9,
            "timeLastUsed": now - 10**8, "timePasswordChanged": now - 10**8,
            "timesUsed": 3})
    nss.write(profile / "key4.db")
    write(profile / "logins.json", {
        "nextId": len(entries) + 1, "logins": entries, "version": 3})


def mozilla_cookies(path, version, cookies, opened=False):
    """`cookies`: (host, name, value, days, originAttributes). `opened`: as
    while the browser runs, the cookies still in the journal."""
    unit = 1000 if version >= 16 else 1
    path.parent.mkdir(parents=True, exist_ok=True)
    work = path.with_name("travail.sqlite") if opened else path
    db = sqlite3.connect(work)
    if opened:
        db.execute("PRAGMA journal_mode=WAL")
        db.execute("PRAGMA wal_autocheckpoint=0")
    db.executescript(f"""
        CREATE TABLE moz_cookies(id INTEGER PRIMARY KEY,
            originAttributes TEXT NOT NULL DEFAULT '', name TEXT, value TEXT,
            host TEXT, path TEXT, expiry INTEGER, lastAccessed INTEGER,
            creationTime INTEGER, isSecure INTEGER, isHttpOnly INTEGER,
            inBrowserElement INTEGER DEFAULT 0, sameSite INTEGER DEFAULT 0,
            schemeMap INTEGER DEFAULT 0);
        PRAGMA user_version = {version};""")
    for host, name, value, days, attributes in cookies:
        db.execute("INSERT INTO moz_cookies VALUES "
                   "(NULL, ?, ?, ?, ?, '/', ?, ?, ?, 1, 1, 0, 1, 2)",
                   (attributes, name, value, host,
                    int((NOW + days * DAY) * unit), int(NOW * 1_000_000),
                    int(NOW * 1_000_000)))
    db.commit()
    if opened:
        shutil.copy(work, path)
        shutil.copy(f"{work}-wal", f"{path}-wal")
    db.close()
    if opened:
        work.unlink()


def chromium_keywords(path, prefix):
    search = "https://{}/?q={{searchTerms}}".format
    rows = [
        # Name, shortcut, address, replaceable, built in, on, starter pack,
        # company's.
        ("Google", "google.com", "{google:baseURL}search?q={searchTerms}", 1,
         1, 0, 0, 0),
        (f"Wiki {prefix}", "w", search("wiki.example"), 0, 0, 1, 0, 0),
        (f"Code {prefix}", prefix, search(f"{prefix}.example"), 0, 0, 1, 0, 0),
        ("Vu en passant", "passant.example", search("passant.example"), 1, 0,
         0, 0, 0),
        ("Éteint", "e", search("eteint.example"), 0, 0, 2, 0, 0),
        ("Historique", "@history", "chrome://history/?q={searchTerms}", 0, 0,
         1, 2, 0),
        ("Entreprise", "ent", search("entreprise.example"), 0, 0, 1, 0, 1),
        ("Sans recherche", "s", "https://sans.example/", 0, 0, 1, 0, 0)]
    database(path, """
        CREATE TABLE keywords(id INTEGER PRIMARY KEY, short_name VARCHAR,
            keyword VARCHAR, url VARCHAR, safe_for_autoreplace INTEGER,
            prepopulate_id INTEGER, is_active INTEGER,
            starter_pack_id INTEGER, created_by_policy INTEGER,
            input_encodings VARCHAR, search_url_post_params VARCHAR);""",
             {"keywords": [(None, *row, "UTF-8", "") for row in rows]})


def lz4_block(data):
    """An LZ4 block: greedy matches, enough to exercise the reader."""
    out = bytearray()
    seen = {}
    anchor = i = 0

    def length(value):
        extra = bytearray()
        if value >= 15:
            value -= 15
            while value >= 255:
                extra.append(255)
                value -= 255
            extra.append(value)
        return bytes(extra)

    # The format's end: the last 5 bytes are literals, the last match starts
    # 12 bytes before the end at least.
    while i < len(data) - 12:
        key = data[i:i + 4]
        at = seen.get(key)
        seen[key] = i
        if at is None or i - at > 65535:
            i += 1
            continue
        size = 4
        while i + size < len(data) - 5 and data[at + size] == data[i + size]:
            size += 1
        literals = data[anchor:i]
        out.append(min(len(literals), 15) << 4 | min(size - 4, 15))
        out += length(len(literals)) + literals
        out += struct.pack("<H", i - at) + length(size - 4)
        i += size
        anchor = i
    literals = data[anchor:]
    out.append(min(len(literals), 15) << 4)
    out += length(len(literals)) + literals
    return bytes(out)


def moz_lz4(value):
    data = json.dumps(value, ensure_ascii=False).encode()
    return b"mozLz40\0" + struct.pack("<I", len(data)) + lz4_block(data)


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(content, bytes):
        path.write_bytes(content)
    elif isinstance(content, str):
        path.write_text(content, encoding="utf-8")
    else:
        path.write_text(json.dumps(content, ensure_ascii=False, indent=1),
                        encoding="utf-8")


def database(path, script, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with sqlite3.connect(path) as db:
        db.executescript(script)
        for table, lines in rows.items():
            for line in lines:
                marks = ", ".join("?" * len(line))
                db.execute(f"INSERT INTO {table} VALUES ({marks})", line)
    db.close()


def chromium_history(path, site, pages):
    """`pages` pages, each seen on two days; one too old, one hidden."""
    urls, visits = [], []
    link = 0x30000000  # A link, chain start and end.
    # All within the 90 days Bro takes.
    step = min(3600, 80 * DAY / pages)
    for n in range(1, pages + 1):
        last = NOW - n * step
        urls.append((n, f"https://{site}/page/{n}", f"Page {n} de {site}", 2,
                     1 if n == 1 else 0, chromium_time(last), 0))
        visits.append((None, n, chromium_time(last), link))
        visits.append((None, n, chromium_time(last - DAY), link))
    urls.append((pages + 1, f"https://{site}/vieille", "Vieille page", 1, 0,
                 chromium_time(NOW - 200 * DAY), 0))
    visits.append((None, pages + 1, chromium_time(NOW - 200 * DAY), link))
    urls.append((pages + 2, f"https://{site}/cadre", "Cadre", 1, 0,
                 chromium_time(NOW), 1))
    visits.append((None, pages + 2, chromium_time(NOW), link | 3))
    database(path, """
        CREATE TABLE urls(id INTEGER PRIMARY KEY, url LONGVARCHAR,
            title LONGVARCHAR, visit_count INTEGER, typed_count INTEGER,
            last_visit_time INTEGER, hidden INTEGER);
        CREATE TABLE visits(id INTEGER PRIMARY KEY, url INTEGER,
            visit_time INTEGER, transition INTEGER);""",
             {"urls": urls, "visits": visits})


def chromium_logins(path, secret, logins):
    rows = []
    for url, name, password, blocked in logins:
        value = encrypt(secret, password.encode()) if password else b""
        rows.append((url + "login", url, "user", name, "pass", value, url,
                     chromium_time(NOW - 30 * DAY), blocked, 0,
                     chromium_time(NOW - DAY), chromium_time(NOW - 9 * DAY),
                     ""))
    database(path, """
        CREATE TABLE logins(origin_url VARCHAR, action_url VARCHAR,
            username_element VARCHAR, username_value VARCHAR,
            password_element VARCHAR, password_value BLOB,
            signon_realm VARCHAR, date_created INTEGER,
            blacklisted_by_user INTEGER, scheme INTEGER,
            date_last_used INTEGER, date_password_modified INTEGER,
            federation_url VARCHAR);""", {"logins": rows})


def chromium_cookies(path, secret, cookies):
    rows = []
    for host, name, value, days, *inside in cookies:
        plain = hashlib.sha256(host.encode()).digest() + value.encode()
        encrypted = encrypt(secret, plain)
        if value == "illisible":
            # Windows's newer way, which no key of a Mac opens.
            encrypted = b"v20" + encrypted[3:]
        expires = chromium_time(NOW + days * DAY) if days else 0
        created = chromium_time(NOW - 5 * DAY)
        rows.append((created, host, *(inside or [""]), name, "", encrypted, "/",
                     expires, 1, 1, created, 1, 1, 1, 1, 2, 443))
    database(path, """
        CREATE TABLE meta(key LONGVARCHAR PRIMARY KEY, value LONGVARCHAR);
        INSERT INTO meta VALUES ('version', '24');
        CREATE TABLE cookies(creation_utc INTEGER, host_key TEXT,
            top_frame_site_key TEXT, name TEXT, value TEXT,
            encrypted_value BLOB, path TEXT, expires_utc INTEGER,
            is_secure INTEGER, is_httponly INTEGER, last_access_utc INTEGER,
            has_expires INTEGER, is_persistent INTEGER, priority INTEGER,
            samesite INTEGER, source_scheme INTEGER, source_port INTEGER);""",
             {"cookies": rows})


def make_arc(root):
    arc = root / "Arc"
    tab = lambda id, title, url: (id, {
        "id": id, "title": None, "childrenIds": [],
        "data": {"tab": {"savedURL": url, "savedTitle": title}}})
    items = [
        ("P1", {"id": "P1", "childrenIds": ["T1", "F1"],
                "data": {"itemContainer": {}}}),
        ("P2", {"id": "P2", "childrenIds": ["T3"],
                "data": {"itemContainer": {}}}),
        ("TOP", {"id": "TOP", "childrenIds": ["T4"],
                 "data": {"itemContainer": {}}}),
        ("F1", {"id": "F1", "title": "Projets", "childrenIds": ["T2"],
                "data": {"list": {}}}),
        tab("T1", "Tableau de bord", "https://tableau.example/"),
        tab("T2", "Cahier", "https://cahier.example/projet"),
        tab("T3", "Recettes", "https://recettes.example/"),
        tab("T4", "Courrier", "https://courrier.example/"),
    ]
    write(arc / "StorableSidebar.json", {"sidebar": {"containers": [
        {"global": {}},
        {"topAppsContainerIDs": [{"default": True}, "TOP"],
         "spaces": [x for id, title, pinned in
                    [("S1", "Atelier", "P1"), ("S2", "Maison", "P2")]
                    for x in (id, {"id": id, "title": title,
                                   "profile": {"default": True} if id == "S1"
                                   else {"custom": {"_0": {
                                       "directoryBasename": "Profile 1"}}},
                                   "containerIDs": ["pinned", pinned]})],
         "items": [x for pair in items for x in pair]}]}})
    archived = []
    for n, (space, days) in enumerate([("S1", 1), ("S2", 3), ("S1", 12),
                                       ("S9", 2), ("S1", 90)]):
        archived += [f"A{n}", {
            "reason": "auto", "archivedAt": NOW - days * DAY - APPLE_EPOCH,
            "source": {"space": {"_0": space}},
            "sidebarItem": {"id": f"A{n}", "title": None, "data": {"tab": {
                "savedURL": f"https://archive.example/{n}",
                "savedTitle": f"Onglet archivé {n}"}}}}]
    write(arc / "StorableArchiveItems.json", {"items": archived})
    profile = arc / "User Data/Default"
    write(arc / "User Data/Local State", {"profile": {
        "last_used": "Profile 1", "info_cache": {
            "Default": {"name": "Perso"}, "Profile 1": {"name": "Bureau"}}}})
    secret = KEYCHAIN["Arc Safe Storage"]
    chromium_history(profile / "History", "arc.example", 40)
    chromium_logins(profile / "Login Data", secret, [
        ("https://arc.example/", "lea", "mot-de-passe-arc", 0)])
    chromium_keywords(profile / "Web Data", "arc")
    # One site, an account in each profile: the first Space's comes in.
    chromium_cookies(profile / "Cookies", secret, [
        ("courriel.example", "compte", "perso", 60)])
    other = arc / "User Data/Profile 1"
    chromium_history(other / "History", "bureau.example", 5)
    chromium_cookies(other / "Cookies", secret, [
        ("courriel.example", "compte", "bureau", 60),
        ("bureau.example", "compte", "bureau", 60)])


def make_chrome(root, pages_at_home):
    chrome = root / "Google/Chrome"
    secret = KEYCHAIN["Chrome Safe Storage"]
    write(chrome / "Local State", {"profile": {
        "last_used": "Profile 1", "info_cache": {
            "Default": {"name": "Maison"}, "Profile 1": {"name": "Travail"}}}})
    for folder, site, pages in [("Default", "maison.example", pages_at_home),
                                ("Profile 1", "travail.example", 30)]:
        profile = chrome / folder
        chromium_history(profile / "History", site, pages)
        write(profile / "Bookmarks", {"version": 1, "roots": {
            "bookmark_bar": {"type": "folder", "name": "", "children": [
                {"type": "url", "name": f"Accueil {site}",
                 "url": f"https://{site}/"},
                {"type": "folder", "name": "Lecture", "children": [
                    {"type": "url", "name": "Un article",
                     "url": f"https://{site}/article"}]}]},
            "other": {"type": "folder", "name": "", "children": []},
            "synced": {"type": "folder", "name": "", "children": []}}})
    profile = chrome / "Default"
    chromium_logins(profile / "Login Data", secret, [
        ("https://maison.example/", "lea", "motdepasse-é-1", 0),
        ("https://boutique.example/", "lea@exemple.fr", "motdepasse-2", 0),
        ("https://jamais.example/", "", "", 1),
        ("android://abc@com.example.app/", "lea", "motdepasse-3", 0)])
    chromium_cookies(profile / "Cookies", secret, [
        ("maison.example", "session", "connecte-maison", 0),
        (".boutique.example", "jeton", "connecte-boutique", 60),
        ("www.boutique.example", "panier", "3", 60),
        (".vieux.example", "fini", "x", -2),
        ("windows.example", "jeton", "illisible", 60),
        (".video.example", "dedans", "x", 60, "https://maison.example")])
    chromium_keywords(profile / "Web Data", "chrome")
    write(profile / "Secure Preferences", {"extensions": {"settings": {
        "a" * 32: {"location": 1, "from_webstore": True,
                   "path": "a" * 32 + "/1.0_0"},
        "b" * 32: {"location": 5, "from_webstore": True,
                   "path": "b" * 32 + "/1.0_0"}}}})
    extension = profile / "Extensions" / ("a" * 32) / "1.0_0"
    write(extension / "manifest.json", {
        "name": "__MSG_appName__", "version": "1.0", "manifest_version": 3,
        "default_locale": "fr"})
    write(extension / "_locales/fr/messages.json",
          {"appname": {"message": "Extension d’essai"}})


def make_brave(root):
    profile = root / "BraveSoftware/Brave-Browser/Default"
    chromium_history(profile / "History", "brave.example", 10)
    chromium_logins(profile / "Login Data", "jamais-donne", [
        ("https://brave.example/", "lea", "illisible", 0)])
    # A damaged file: the rest must come in all the same.
    write(profile / "Cookies", b"ceci n'est pas une base")


def make_places(path, site, pages):
    places, visits = [], []
    for n in range(1, pages + 1):
        last = NOW - n * 1800
        places.append((n, f"https://{site}/{n}", f"{site} {n}", 1, 0, 0,
                       int(last * 1_000_000)))
        visits.append((None, 0, n, int(last * 1_000_000), 1))
    guids = [("root________", 0), ("menu________", 1), ("toolbar_____", 1),
             ("tags________", 1), ("unfiled_____", 1), ("mobile______", 1)]
    bookmarks = [(i + 1, 2, None, parent, i, "", guid)
                 for i, (guid, parent) in enumerate(guids)]
    bookmarks += [(10, 1, 1, 3, 0, "Accueil", "bookmark0001"),
                  (11, 2, None, 3, 1, "Dossier", "bookmark0002"),
                  (12, 1, 2, 11, 0, None, "bookmark0003"),
                  (13, 1, 3, 2, 0, "Au menu", "bookmark0004")]
    database(path, """
        CREATE TABLE moz_places(id INTEGER PRIMARY KEY, url LONGVARCHAR,
            title LONGVARCHAR, visit_count INTEGER, hidden INTEGER,
            typed INTEGER, last_visit_date INTEGER);
        CREATE TABLE moz_historyvisits(id INTEGER PRIMARY KEY,
            from_visit INTEGER, place_id INTEGER, visit_date INTEGER,
            visit_type INTEGER);
        CREATE TABLE moz_bookmarks(id INTEGER PRIMARY KEY, type INTEGER,
            fk INTEGER, parent INTEGER, position INTEGER, title LONGVARCHAR,
            guid TEXT);""",
             {"moz_places": places, "moz_historyvisits": visits,
              "moz_bookmarks": bookmarks})


def make_old_zen(profile):
    """Before Zen's session kept its Spaces: two tables in places.sqlite."""
    make_places(profile / "places.sqlite", "ancien.example", 5)
    space = lambda id, name, at, colors: (
        None, id, name, "", at, json.dumps(colors))
    pin = lambda id, title, url, at, **more: (
        None, id, title, url, "{a1}", at, more.get("essential", 0),
        more.get("group", 0), more.get("edited", 0), more.get("inside"))
    database(profile / "places.sqlite", """
        CREATE TABLE zen_workspaces(id INTEGER PRIMARY KEY, uuid TEXT,
            name TEXT, icon TEXT, position INTEGER, theme_colors TEXT);
        CREATE TABLE zen_pins(id INTEGER PRIMARY KEY, uuid TEXT, title TEXT,
            url TEXT, workspace_uuid TEXT, position INTEGER,
            is_essential BOOLEAN, is_group BOOLEAN, edited_title BOOLEAN,
            folder_parent_uuid TEXT);""", {
        "zen_workspaces": [
            space("{a2}", "Ancien second", 2000, []),
            space("{a1}", "Ancien premier", 1000, [{"c": [40, 90, 230]}])],
        "zen_pins": [
            pin("{p3}", "Dans le dossier", "https://dedans.example/", 3,
                inside="{p2}"),
            pin("{p1}", "Seul", "https://seul.example/", 1, edited=1),
            pin("{p2}", "Vieux dossier", None, 2, group=1),
            pin("{p4}", "Essentiel", "https://essentiel.example/", 4,
                essential=1)]})


def make_mozilla(root):
    for folder, site, others in [
            ("Firefox", "firefox.example", ["protégé"]),
            ("zen", "zen.example", ["ancien"])]:
        write(root / folder / "profiles.ini",
              "[Profile1]\nName=" + others[0] + "\nIsRelative=1\n"
              f"Path=Profiles/{others[0]}\n\n"
              "[Install1234]\nDefault=Profiles/essai.default\nLocked=1\n\n"
              "[Profile0]\nName=essai\nIsRelative=1\n"
              "Path=Profiles/essai.default\n"
              + ("StoreID=ab12\n" if folder == "Firefox" else ""))
        make_places(root / folder / "Profiles/essai.default/places.sqlite",
                    site, 60)
    firefox = root / "Firefox/Profiles"
    nss = Nss()
    mozilla_logins(firefox / "essai.default", nss, [
        ("https://firefox.example", "léa", "motdepasse-é-firefox", "aes",
         None),
        # Saved before Firefox 144, with the key of then.
        ("https://ancien.example", "lea", "motdepasse-3des", "3des", None),
        ("https://serveur.example", "lea", "motdepasse-serveur", "aes",
         "Zone privée"),
        ("ftp://fichiers.example", "lea", "x", "aes", None),
        ("chrome://FirefoxAccounts", "lea", "x", "aes", "Firefox Accounts")])
    logins = json.loads((firefox / "essai.default/logins.json").read_text())
    logins["logins"].append(dict(
        logins["logins"][0], id=9, hostname="https://abime.example",
        encryptedPassword=Nss().encrypt("perdu")))
    write(firefox / "essai.default/logins.json", logins)
    mozilla_cookies(firefox / "essai.default/cookies.sqlite", 17, [
        ("firefox.example", "session", "connecte-firefox", 60, ""),
        (".boutique.example", "jeton", "connecte-boutique", 60, ""),
        ("vieux.example", "fini", "x", -1, ""),
        (".pub.example", "suivi", "x", 60,
         "^partitionKey=%28https%2Cfirefox.example%29"),
        ("boite.example", "compte", "x", 60, "^userContextId=2")],
                    opened=True)
    # Behind a primary password: Bro only says what to do.
    make_places(firefox / "protégé/places.sqlite", "protege.example", 5)
    mozilla_logins(firefox / "protégé", Nss("mot de passe principal"), [
        ("https://protege.example", "lea", "x", "aes", None)])
    # Made with the profiles menu of Firefox 138 and later.
    make_places(firefox / "menu/places.sqlite", "menu.example", 5)
    database(root / "Firefox/Profile Groups/ab12.sqlite", """
        CREATE TABLE Profiles(id INTEGER PRIMARY KEY, path TEXT UNIQUE,
            name TEXT, avatar TEXT, themeId TEXT, themeFg TEXT,
            themeBg TEXT);""", {"Profiles": [
        (1, "Profiles/essai.default", "Essai", "", "", "", ""),
        (2, "Profiles/menu", "Du menu", "", "", "", "")]})

    zen = root / "zen/Profiles"
    mozilla_logins(zen / "essai.default", Nss(old=True), [
        ("https://zen.example", "lea", "motdepasse-zen", "3des", None)])
    mozilla_cookies(zen / "essai.default/cookies.sqlite", 12, [
        ("zen.example", "session", "connecte-zen", 60, ""),
        (".vieux.example", "fini", "x", -1, "")])
    make_old_zen(zen / "ancien")
    tab = lambda space, title, url, **more: dict({
        "zenWorkspace": space, "index": 1,
        "entries": [{"url": url, "title": title}]}, **more)
    write(root / "zen/Profiles/essai.default/zen-sessions.jsonlz4", moz_lz4({
        "spaces": [
            {"uuid": "{z2}", "name": "Zen loisirs", "position": 2000,
             "theme": {"gradientColors": []}},
            {"uuid": "{z1}", "name": "Zen travail", "position": 1000,
             "theme": {"gradientColors": [{"c": [40, 90, 230]}]}}],
        "folders": [{"id": "f1", "name": "Dossier Zen", "parentId": None}],
        "tabs": [
            tab("{z1}", "Suivi", "https://suivi.example/", pinned=True),
            tab("{z1}", "Plan", "https://plan.example/", pinned=True,
                groupId="f1"),
            tab("{z2}", "Musique", "https://musique.example/", pinned=True),
            tab("{z1}", "Messages", "https://messages.example/", pinned=True,
                zenEssential=True),
            tab("{z1}", "Onglet du jour", "https://jour.example/")]}))


SAFARI_HTML = """<!DOCTYPE NETSCAPE-Bookmark-file-1>
<HTML><META HTTP-EQUIV="Content-Type" CONTENT="text/html; charset=UTF-8">
<Title>Signets</Title><H1>Signets</H1>
<DT><H3 FOLDED>Favoris</H3>
<DL><p>
<DT><A HREF="https://safari.example/?a=1&amp;b=2">Safari &amp; compagnie</A>
</DL><p>
<DT><H3 FOLDED id="com.apple.ReadingList">Liste de lecture</H3>
<DL><p>
<DT><A HREF="https://plustard.example/">Plus tard</A>
</DL><p>
</HTML>
"""
SAFARI_CSV = ("Title,URL,Username,Password,Notes,OTPAuth\n"
              "Exemple,https://safari.example/,lea,motdepasse-safari,,\n"
              "Sans mot de passe,https://vide.example/,lea,,,\n")


def make_safari(home):
    folder = home / "Library/Safari"
    visits = [(n, n, NOW - n * 7200 - APPLE_EPOCH, f"Safari {n}", 1)
              for n in range(1, 26)]
    items = [(n, f"https://safari.example/{n}", 1) for n in range(1, 26)]
    database(folder / "History.db", """
        CREATE TABLE history_items(id INTEGER PRIMARY KEY, url TEXT,
            visit_count INTEGER);
        CREATE TABLE history_visits(id INTEGER PRIMARY KEY,
            history_item INTEGER, visit_time REAL, title TEXT,
            load_successful BOOLEAN);""",
             {"history_items": items, "history_visits": visits})
    leaf = lambda title, url: {
        "WebBookmarkType": "WebBookmarkTypeLeaf", "URLString": url,
        "URIDictionary": {"title": title}}
    write(folder / "Bookmarks.plist", plistlib.dumps({
        "WebBookmarkType": "WebBookmarkTypeList", "Title": "",
        "Children": [{"WebBookmarkType": "WebBookmarkTypeList",
                      "Title": "BookmarksBar",
                      "Children": [leaf("Safari", "https://safari.example/")],
                      }]}, fmt=plistlib.FMT_BINARY))
    history = {"metadata": {"data_type": "history", "schema_version": 1},
               "history": [{"url": f"https://exporte.example/{n}",
                            "title": f"Exportée {n}", "visit_count": 1,
                            "time_usec": int((NOW - n * 3600) * 1_000_000)}
                           for n in range(1, 11)]}
    exports = home / "Fichiers"
    exports.mkdir()
    with zipfile.ZipFile(exports / "Export de Safari.zip", "w",
                         zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("Export/Signets.html", SAFARI_HTML)
        archive.writestr("Export/Historique.json", json.dumps(history))
        archive.writestr("Export/Mots de passe.csv", SAFARI_CSV)
        archive.writestr("Export/Cartes.json", '{"payment_cards": []}')
        archive.writestr("__MACOSX/Export/._Signets.html", "x")
    write(exports / "Signets.html", SAFARI_HTML)
    write(exports / "Mots de passe.csv", SAFARI_CSV)


def main():
    big = sys.argv[2:] == ["--gros"]
    if len(sys.argv) != 2 and not big:
        sys.exit(__doc__)
    home = pathlib.Path(sys.argv[1]).resolve()
    if home == pathlib.Path.home().resolve() or (home / "Library").is_symlink():
        sys.exit("Pas dans un vrai dossier de départ.")
    if home.exists():
        if any(home.iterdir()) and not (home / MARKER).exists():
            sys.exit(f"{home} n'est pas vide : donnez un nouveau dossier.")
        shutil.rmtree(home)
    home.mkdir(parents=True)
    write(home / MARKER, "Fait par scripts/fake-browsers.py\n")
    write(home / "keychain.json", KEYCHAIN)
    root = home / "Library/Application Support"
    make_arc(root)
    make_chrome(root, 150_000 if big else 1200)
    make_brave(root)
    make_mozilla(root)
    make_safari(home)
    print(f"Fait : {home}\nLancez Bro avec --bro-import-root={home}")


if __name__ == "__main__":
    main()
