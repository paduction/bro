#include "bro/browser/import/mozilla_data.h"

#include <stdint.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/import/nss_keys.h"
#include "bro/browser/import/safe_storage.h"
#include "bro/browser/ui/bro_strings.h"
#include "sql/statement.h"

namespace bro::importer {

namespace {

constexpr int kMaxVisits = 200000;
constexpr int kMaxBookmarks = 20000;
constexpr int kMaxCookies = 100000;
constexpr size_t kMaxLogins = 100000;
constexpr size_t kMaxJsonSize = 64 * 1024 * 1024;
// Folders in folders beyond this are a loop more than someone's order.
constexpr int kMaxDepth = 32;

// password_manager::PasswordForm::Scheme::kBasic.
constexpr int kBasicScheme = 1;

// From this version of cookies.sqlite (Firefox 142), a cookie's end is in
// milliseconds; in seconds before.
constexpr int kExpiryInMillisecondsVersion = 16;
// nsICookie::SCHEME_HTTPS, in schemeMap.
constexpr int kHttpsSchemeBit = 2;

// nsINavHistoryService's transitions Bro leaves out: pages inside pages
// (TRANSITION_EMBED 4, TRANSITION_FRAMED_LINK 8) and downloads (7). The pages
// that only redirected are hidden.
constexpr char kVisitsQuery[] =
    "SELECT p.url, p.title, v.visit_date, p.visit_count, p.typed "
    "FROM moz_historyvisits v JOIN moz_places p ON v.place_id = p.id "
    "WHERE p.hidden = 0 AND v.visit_date >= ? AND v.visit_type NOT IN "
    "(4, 7, 8) ORDER BY v.visit_date DESC LIMIT ?";

struct Node {
  int64_t id;
  bool folder;
  std::string title;
  std::string url;
};
using Children = std::map<int64_t, std::vector<Node>>;

void AddNodes(const Children& all,
              int64_t parent,
              int depth,
              spaces::PinnedTree& into) {
  auto it = all.find(parent);
  if (it == all.end() || depth > kMaxDepth) {
    return;
  }
  for (const Node& node : it->second) {
    if (!node.folder) {
      const GURL url(node.url);
      if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
        into.push_back(spaces::PinnedEntry::Site(
            node.title.empty() ? url.GetHost() : node.title, url.spec()));
      }
      continue;
    }
    spaces::PinnedEntry folder = spaces::PinnedEntry::Folder(node.title);
    folder.expanded = false;
    AddNodes(all, node.id, depth + 1, folder.children);
    if (!folder.children.empty()) {
      into.push_back(std::move(folder));
    }
  }
}

}  // namespace

ImportedBookmarks::ImportedBookmarks() = default;
ImportedBookmarks::ImportedBookmarks(ImportedBookmarks&&) = default;
ImportedBookmarks& ImportedBookmarks::operator=(ImportedBookmarks&&) = default;
ImportedBookmarks::~ImportedBookmarks() = default;

ImportedHistory ReadMozillaHistory(const base::FilePath& profile,
                                   base::Time since) {
  ImportedHistory result;
  DatabaseCopy copy;
  result.status = copy.Open(profile.Append("places.sqlite"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("moz_places",
                {"id", "url", "title", "visit_count", "hidden", "typed"}) ||
      !copy.Has("moz_historyvisits",
                {"place_id", "visit_date", "visit_type"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  sql::Statement row(copy.db().GetUniqueStatement(kVisitsQuery));
  // Microseconds since 1970.
  row.BindInt64(0, (since - base::Time::UnixEpoch()).InMicroseconds());
  row.BindInt(1, kMaxVisits);
  while (row.Step()) {
    GURL url = HistoryUrl(GURL(row.ColumnStringView(0)));
    if (!url.is_empty()) {
      result.visits.push_back(
          {std::move(url), row.ColumnString16(1),
           base::Time::UnixEpoch() + base::Microseconds(row.ColumnInt64(2)),
           std::max(1, row.ColumnInt(3)), std::max(0, row.ColumnInt(4))});
    }
  }
  if (!row.Succeeded() && result.visits.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

ImportedBookmarks ReadMozillaBookmarks(const base::FilePath& profile) {
  ImportedBookmarks result;
  DatabaseCopy copy;
  result.status = copy.Open(profile.Append("places.sqlite"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("moz_bookmarks",
                {"id", "type", "fk", "parent", "position", "title", "guid"}) ||
      !copy.Has("moz_places", {"id", "url", "title"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  Children all;
  // Its lists, known by a fixed guid in every profile. Its labels
  // ("tags________") are not sites.
  std::map<std::string, int64_t> lists;
  sql::Statement row(copy.db().GetUniqueStatement(
      "SELECT b.id, b.type, b.parent, b.guid, "
      "IFNULL(NULLIF(b.title, ''), p.title), p.url "
      "FROM moz_bookmarks b LEFT JOIN moz_places p ON b.fk = p.id "
      "WHERE b.type IN (1, 2) ORDER BY b.parent, b.position LIMIT ?"));
  row.BindInt(0, kMaxBookmarks);
  while (row.Step()) {
    const int64_t id = row.ColumnInt64(0);
    const std::string guid = row.ColumnString(3);
    if (guid.ends_with("___")) {
      lists[guid] = id;
    }
    all[row.ColumnInt64(2)].push_back({id, row.ColumnInt(1) == 2,
                                       row.ColumnString(4),
                                       row.ColumnString(5)});
  }
  if (!row.Succeeded() && all.empty()) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  if (auto toolbar = lists.find("toolbar_____"); toolbar != lists.end()) {
    AddNodes(all, toolbar->second, 0, result.tree);
  }
  const std::pair<const char*, std::u16string> others[] = {
      {"menu________", Tr(u"Menu des favoris")},
      {"unfiled_____", Tr(u"Autres favoris")},
      {"mobile______", Tr(u"Favoris sur mobile")},
  };
  for (const auto& [guid, title] : others) {
    auto list = lists.find(guid);
    if (list == lists.end()) {
      continue;
    }
    spaces::PinnedEntry folder =
        spaces::PinnedEntry::Folder(base::UTF16ToUTF8(title));
    folder.expanded = false;
    AddNodes(all, list->second, 0, folder.children);
    if (!folder.children.empty()) {
      result.tree.push_back(std::move(folder));
    }
  }
  return result;
}

ImportedLogins ReadMozillaLogins(const base::FilePath& profile) {
  ImportedLogins result;
  const base::FilePath file = profile.Append("logins.json");
  if (!base::PathExists(file)) {
    return result;
  }
  std::string json;
  std::optional<base::DictValue> root;
  if (base::ReadFileToStringWithMaxSize(file, &json, kMaxJsonSize)) {
    // A name cut in the middle of an emoji is no reason to lose the rest.
    root = base::JSONReader::ReadDict(json,
                                      base::JSON_REPLACE_INVALID_CHARACTERS);
  }
  const base::ListValue* logins = root ? root->FindList("logins") : nullptr;
  if (!logins) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  // Firefox's own account is kept among them.
  auto is_site = [](const base::Value& value) {
    const std::string* site =
        value.is_dict() ? value.GetDict().FindString("hostname") : nullptr;
    return site && !site->starts_with("chrome://");
  };
  if (std::ranges::none_of(*logins, is_site)) {
    return result;
  }
  NssKeys keys;
  result.status = keys.Open(profile);
  if (result.status != ReadStatus::kOk) {
    // Passwords without their key.
    if (result.status == ReadStatus::kMissing) {
      result.status = ReadStatus::kUnreadable;
    }
    return result;
  }
  auto decrypt = [&](const base::DictValue& entry, std::string_view name) {
    const std::string* text = entry.FindString(name);
    std::string encrypted;
    std::optional<std::string> plain;
    if (text && base::Base64Decode(*text, &encrypted,
                                   base::Base64DecodePolicy::kForgiving)) {
      plain = keys.Decrypt(base::as_byte_span(encrypted));
    }
    if (plain && !base::IsStringUTF8(*plain)) {
      Wipe(*plain);
      plain.reset();
    }
    return plain;
  };
  // Milliseconds since 1970.
  auto time = [](const base::DictValue& entry, std::string_view name) {
    const double date = entry.FindDouble(name).value_or(0);
    return date > 0 ? base::Time::FromMillisecondsSinceUnixEpoch(date)
                    : base::Time();
  };
  for (const base::Value& value : *logins) {
    if (result.logins.size() >= kMaxLogins) {
      break;
    }
    if (!is_site(value)) {
      continue;
    }
    const base::DictValue& entry = value.GetDict();
    ImportedLogin login;
    login.url = GURL(*entry.FindString("hostname"));
    if (!login.url.is_valid() || !login.url.SchemeIsHTTPOrHTTPS()) {
      ++result.ignored;
      continue;
    }
    std::optional<std::string> username = decrypt(entry, "encryptedUsername");
    std::optional<std::string> password = decrypt(entry, "encryptedPassword");
    if (!username || !password) {
      if (password) {
        Wipe(*password);
      }
      ++result.undecrypted;
      continue;
    }
    if (password->empty()) {
      continue;
    }
    login.username = base::UTF8ToUTF16(*username);
    login.password = base::UTF8ToUTF16(*password);
    Wipe(*password);
    // As password_manager names them: the site, with the server's own name of
    // the place for the passwords asked by a window of the browser.
    login.signon_realm = login.url.DeprecatedGetOriginAsURL().spec();
    const std::string* realm = entry.FindString("httpRealm");
    if (realm) {
      login.signon_realm += *realm;
      login.scheme = kBasicScheme;
    } else {
      // Can be empty, or "javascript:".
      if (const std::string* action = entry.FindString("formSubmitURL")) {
        const GURL url(*action);
        if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
          login.action = url;
        }
      }
      if (const std::string* field = entry.FindString("usernameField")) {
        login.username_element = base::UTF8ToUTF16(*field);
      }
      if (const std::string* field = entry.FindString("passwordField")) {
        login.password_element = base::UTF8ToUTF16(*field);
      }
    }
    login.created = time(entry, "timeCreated");
    login.last_used = time(entry, "timeLastUsed");
    login.password_modified = time(entry, "timePasswordChanged");
    result.logins.push_back(std::move(login));
  }
  return result;
}

ImportedCookies ReadMozillaCookies(const base::FilePath& profile) {
  ImportedCookies result;
  DatabaseCopy copy;
  result.status = copy.Open(profile.Append("cookies.sqlite"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("moz_cookies", {"originAttributes", "name", "value", "host",
                                "path", "expiry", "isSecure", "isHttpOnly"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  int version = 0;
  {
    sql::Statement row(copy.db().GetUniqueStatement("PRAGMA user_version"));
    if (row.Step()) {
      version = row.ColumnInt(0);
    }
  }
  auto any = [&](base::cstring_view query) {
    sql::Statement row(copy.db().GetUniqueStatement(query));
    return row.Step();
  };
  result.partitioned =
      any("SELECT 1 FROM moz_cookies WHERE originAttributes LIKE "
          "'%partitionKey=%' OR originAttributes LIKE '%firstPartyDomain=%' "
          "LIMIT 1");
  result.containers =
      any("SELECT 1 FROM moz_cookies WHERE originAttributes LIKE "
          "'%userContextId=%' LIMIT 1");
  const char* same_site =
      copy.Has("moz_cookies", {"sameSite"}) ? "sameSite" : "256";
  const char* schemes =
      copy.Has("moz_cookies", {"schemeMap"}) ? "schemeMap" : "0";
  sql::Statement row(copy.db().GetUniqueStatement(base::StrCat(
      {"SELECT host, name, value, path, expiry, isSecure, isHttpOnly, ",
       same_site, ", ", schemes,
       " FROM moz_cookies WHERE originAttributes = '' LIMIT ",
       base::NumberToString(kMaxCookies)})));
  const base::Time now = base::Time::Now();
  while (row.Step()) {
    ImportedCookie cookie;
    const int64_t expiry = row.ColumnInt64(4);
    cookie.expires =
        base::Time::UnixEpoch() + (version >= kExpiryInMillisecondsVersion
                                       ? base::Milliseconds(expiry)
                                       : base::Seconds(expiry));
    if (cookie.expires <= now) {
      continue;
    }
    cookie.host_key = row.ColumnString(0);
    cookie.name = row.ColumnString(1);
    cookie.value = row.ColumnString(2);
    cookie.path = row.ColumnString(3);
    cookie.secure = row.ColumnBool(5);
    cookie.http_only = row.ColumnBool(6);
    // nsICookie: 0 none, 1 lax, 2 strict, 256 not said; before, 0 was also
    // for not said. Chromium takes "none" on secure cookies only.
    const int same_site_value = row.ColumnInt(7);
    if (same_site_value == 1 || same_site_value == 2 ||
        (same_site_value == 0 && cookie.secure)) {
      cookie.same_site = same_site_value;
    }
    cookie.from_https = (row.ColumnInt(8) & kHttpsSchemeBit) != 0;
    result.cookies.push_back(std::move(cookie));
  }
  if (!row.Succeeded() && result.cookies.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

}  // namespace bro::importer
