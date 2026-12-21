#include "bro/browser/import/chromium_data.h"

#include <stdint.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/import/merge_plan.h"
#include "bro/browser/import/safe_storage.h"
#include "crypto/hash.h"
#include "sql/statement.h"

namespace bro::importer {

namespace {

// Far more than anyone's, so a made-up file cannot fill the memory.
constexpr int kMaxVisits = 200000;
constexpr int kMaxRows = 100000;
constexpr size_t kMaxJsonSize = 64 * 1024 * 1024;
constexpr int kMaxSearchEngines = 1000;

// From this version of the cookies' database, the encrypted text starts with
// the SHA-256 of the cookie's host (net/extras/sqlite/
// sqlite_persistent_cookie_store.cc).
constexpr int kCookieHashVersion = 24;

// net::CookieSourceScheme::kSecure.
constexpr int kSecureSourceScheme = 2;

// extensions::mojom::ManifestLocation::kInternal: installed by the user from
// a store.
constexpr int kInstalledFromStore = 1;

std::optional<base::DictValue> ReadJson(const base::FilePath& file) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(file, &json, kMaxJsonSize)) {
    return std::nullopt;
  }
  // A byte order mark may come first in an extension's files.
  std::string_view text = json;
  if (text.starts_with("\xEF\xBB\xBF")) {
    text.remove_prefix(3);
  }
  return base::JSONReader::ReadDict(text,
                                    base::JSON_PARSE_CHROMIUM_EXTENSIONS);
}

// The passwords of one file; into `result`.
void ReadLoginFile(const base::FilePath& file,
                   const SafeStorageKey& key,
                   ImportedLogins& result) {
  DatabaseCopy copy;
  ReadStatus status = copy.Open(file);
  if (status == ReadStatus::kOk &&
      !copy.Has("logins",
                {"origin_url", "action_url", "username_element",
                 "username_value", "password_element", "password_value",
                 "signon_realm", "date_created", "blacklisted_by_user",
                 "scheme"})) {
    status = ReadStatus::kUnreadable;
  }
  if (status != ReadStatus::kOk) {
    // The account's file is often missing: it says nothing of the other.
    if (status != ReadStatus::kMissing &&
        result.status == ReadStatus::kMissing) {
      result.status = status;
    }
    return;
  }
  const char* last_used =
      copy.Has("logins", {"date_last_used"}) ? "date_last_used" : "0";
  const char* modified = copy.Has("logins", {"date_password_modified"})
                             ? "date_password_modified"
                             : "0";
  // "Sign in with…" entries hold no password.
  const char* federated = copy.Has("logins", {"federation_url"})
                              ? " AND IFNULL(federation_url, '') = ''"
                              : "";
  sql::Statement row(copy.db().GetUniqueStatement(base::StrCat(
      {"SELECT origin_url, action_url, username_element, username_value, "
       "password_element, password_value, signon_realm, date_created, scheme, ",
       last_used, ", ", modified,
       " FROM logins WHERE blacklisted_by_user = 0", federated,
       " LIMIT ", base::NumberToString(kMaxRows)})));
  while (row.Step()) {
    ImportedLogin login;
    login.url = GURL(row.ColumnStringView(0));
    login.signon_realm = row.ColumnString(6);
    // An app's password (android://…) has no page to fill.
    if (!login.url.is_valid() || !login.url.SchemeIsHTTPOrHTTPS() ||
        login.signon_realm.empty()) {
      ++result.ignored;
      continue;
    }
    std::optional<std::string> password = key.Decrypt(row.ColumnBlob(5));
    if (!password || !base::IsStringUTF8(*password)) {
      ++result.undecrypted;
      continue;
    }
    if (password->empty()) {
      continue;
    }
    login.password = base::UTF8ToUTF16(*password);
    Wipe(*password);
    login.action = GURL(row.ColumnStringView(1));
    login.username_element = row.ColumnString16(2);
    login.username = row.ColumnString16(3);
    login.password_element = row.ColumnString16(4);
    login.created = row.ColumnTime(7);
    login.scheme = row.ColumnInt(8);
    login.last_used = row.ColumnTime(9);
    login.password_modified = row.ColumnTime(10);
    result.logins.push_back(std::move(login));
  }
  if (row.Succeeded()) {
    result.status = ReadStatus::kOk;
  } else if (result.status == ReadStatus::kMissing) {
    // What was read before the damage still comes in.
    result.status = result.logins.empty() ? ReadStatus::kUnreadable
                                          : ReadStatus::kOk;
  }
}

// `name` of a manifest, put in words when it is a "__MSG_…__" key.
std::string ExtensionName(const base::DictValue& manifest,
                          const base::FilePath& folder) {
  const std::string* name = manifest.FindString("name");
  if (!name) {
    return std::string();
  }
  if (!name->starts_with("__MSG_") || !name->ends_with("__") ||
      name->size() <= 8) {
    return *name;
  }
  const std::string key =
      base::ToLowerASCII(name->substr(6, name->size() - 8));
  const std::string* locale = manifest.FindString("default_locale");
  if (!locale || locale->empty() || locale->find('/') != std::string::npos ||
      *locale == "..") {
    return std::string();
  }
  std::optional<base::DictValue> messages =
      ReadJson(folder.Append("_locales").Append(*locale).Append(
          "messages.json"));
  if (!messages) {
    return std::string();
  }
  for (auto [id, message] : *messages) {
    if (base::ToLowerASCII(id) == key && message.is_dict()) {
      const std::string* text = message.GetDict().FindString("message");
      return text ? *text : std::string();
    }
  }
  return std::string();
}

// 32 letters from a to p, as crx_file::id_util::IdIsValid().
bool IsExtensionId(std::string_view id) {
  return id.size() == 32 &&
         std::ranges::all_of(id, [](char c) { return c >= 'a' && c <= 'p'; });
}

}  // namespace

ImportedHistory ReadChromiumHistory(const base::FilePath& profile,
                                    base::Time since) {
  ImportedHistory result;
  DatabaseCopy copy;
  result.status = copy.Open(profile.Append("History"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("urls", {"id", "url", "title", "visit_count", "typed_count",
                         "hidden"}) ||
      !copy.Has("visits", {"url", "visit_time", "transition"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  // As chrome://history shows them: the last page of a chain of redirects
  // (PAGE_TRANSITION_CHAIN_END), not the frames inside pages (AUTO_SUBFRAME,
  // MANUAL_SUBFRAME).
  sql::Statement row(copy.db().GetUniqueStatement(
      "SELECT urls.url, urls.title, visits.visit_time, urls.visit_count, "
      "urls.typed_count FROM visits JOIN urls ON visits.url = urls.id "
      "WHERE urls.hidden = 0 AND visits.visit_time >= ? "
      "AND (visits.transition & 0x20000000) != 0 "
      "AND (visits.transition & 0xFF) NOT IN (3, 4) "
      "ORDER BY visits.visit_time DESC LIMIT ?"));
  row.BindTime(0, since);
  row.BindInt(1, kMaxVisits);
  while (row.Step()) {
    GURL url = HistoryUrl(GURL(row.ColumnStringView(0)));
    if (!url.is_empty()) {
      result.visits.push_back({std::move(url), row.ColumnString16(1),
                               row.ColumnTime(2),
                               std::max(1, row.ColumnInt(3)),
                               std::max(0, row.ColumnInt(4))});
    }
  }
  if (!row.Succeeded() && result.visits.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

ImportedLogins ReadChromiumLogins(const base::FilePath& profile,
                                  const SafeStorageKey& key) {
  ImportedLogins result;
  ReadLoginFile(profile.Append("Login Data"), key, result);
  // The ones saved in the Google account and not on the device.
  ReadLoginFile(profile.Append("Login Data For Account"), key, result);
  return result;
}

ImportedCookies ReadChromiumCookies(const base::FilePath& profile,
                                    const SafeStorageKey& key) {
  ImportedCookies result;
  // Where it moves to once Chromium's network has a sandbox; the old one can
  // stay behind.
  base::FilePath file = profile.Append("Network/Cookies");
  if (!base::PathExists(file)) {
    file = profile.Append("Cookies");
  }
  DatabaseCopy copy;
  result.status = copy.Open(file);
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("cookies",
                {"host_key", "name", "value", "encrypted_value", "path",
                 "expires_utc", "is_secure", "is_httponly", "samesite",
                 "priority"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  bool hashed = false;
  if (copy.Has("meta", {"key", "value"})) {
    sql::Statement version(copy.db().GetUniqueStatement(
        "SELECT value FROM meta WHERE key = 'version'"));
    hashed = version.Step() && version.ColumnInt(0) >= kCookieHashVersion;
  }
  // A cookie a site keeps apart inside another one would be lost there.
  const char* partitioned = "";
  if (copy.Has("cookies", {"top_frame_site_key"})) {
    partitioned = " WHERE top_frame_site_key = ''";
    sql::Statement apart(copy.db().GetUniqueStatement(
        "SELECT 1 FROM cookies WHERE top_frame_site_key != '' LIMIT 1"));
    result.partitioned = apart.Step();
  }
  const char* scheme =
      copy.Has("cookies", {"source_scheme"}) ? "source_scheme" : "0";
  sql::Statement row(copy.db().GetUniqueStatement(base::StrCat(
      {"SELECT host_key, name, value, encrypted_value, path, expires_utc, "
       "is_secure, is_httponly, samesite, priority, ",
       scheme, " FROM cookies", partitioned, " LIMIT ",
       base::NumberToString(kMaxRows)})));
  const base::Time now = base::Time::Now();
  while (row.Step()) {
    ImportedCookie cookie;
    cookie.expires = row.ColumnTime(5);
    if (!cookie.expires.is_null() && cookie.expires <= now) {
      continue;
    }
    cookie.host_key = row.ColumnString(0);
    cookie.name = row.ColumnString(1);
    cookie.value = row.ColumnString(2);
    const base::span<const uint8_t> encrypted = row.ColumnBlob(3);
    if (cookie.value.empty() && !encrypted.empty()) {
      std::optional<std::string> value = key.Decrypt(encrypted);
      if (value && hashed) {
        const auto hash = crypto::hash::Sha256(cookie.host_key);
        if (value->starts_with(
                base::as_string_view(base::span<const uint8_t>(hash)))) {
          value->erase(0, hash.size());
        } else {
          value.reset();
        }
      }
      if (!value) {
        result.undecrypted_sites.insert(CookieSite(cookie.host_key));
        continue;
      }
      cookie.value = *std::move(value);
    }
    cookie.path = row.ColumnString(4);
    cookie.secure = row.ColumnBool(6);
    cookie.http_only = row.ColumnBool(7);
    cookie.same_site = row.ColumnInt(8);
    cookie.priority = row.ColumnInt(9);
    cookie.from_https = row.ColumnInt(10) == kSecureSourceScheme;
    result.cookies.push_back(std::move(cookie));
  }
  if (!row.Succeeded() && result.cookies.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

ImportedSearchEngines ReadChromiumSearchEngines(const base::FilePath& profile) {
  ImportedSearchEngines result;
  DatabaseCopy copy;
  result.status = copy.Open(profile.Append("Web Data"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("keywords", {"short_name", "keyword", "url",
                             "safe_for_autoreplace", "prepopulate_id"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  // The ones the user made or turned on (TemplateURLData::ActiveStatus: 1 is
  // on, 2 off): not those the browser brings, nor those it noted down from
  // the sites visited.
  std::string mine = "safe_for_autoreplace = 0";
  if (copy.Has("keywords", {"is_active"})) {
    mine = "(is_active = 1 OR (is_active = 0 AND safe_for_autoreplace = 0))";
  }
  // Not the browser's own pages ("@history"), nor a company's.
  if (copy.Has("keywords", {"starter_pack_id"})) {
    mine += " AND IFNULL(starter_pack_id, 0) = 0";
  }
  if (copy.Has("keywords", {"created_by_policy"})) {
    mine += " AND IFNULL(created_by_policy, 0) = 0";
  }
  const char* post = copy.Has("keywords", {"search_url_post_params"})
                         ? "search_url_post_params"
                         : "''";
  const char* encodings =
      copy.Has("keywords", {"input_encodings"}) ? "input_encodings" : "''";
  sql::Statement row(copy.db().GetUniqueStatement(base::StrCat(
      {"SELECT short_name, keyword, url, ", post, ", ", encodings,
       " FROM keywords WHERE prepopulate_id = 0 AND ", mine,
       " ORDER BY id LIMIT ", base::NumberToString(kMaxSearchEngines)})));
  while (row.Step()) {
    ImportedSearchEngine engine;
    engine.name = row.ColumnString16(0);
    engine.keyword = row.ColumnString16(1);
    engine.url = row.ColumnString(2);
    engine.post_params = row.ColumnString(3);
    engine.encodings =
        base::SplitString(row.ColumnString(4), ";", base::TRIM_WHITESPACE,
                          base::SPLIT_WANT_NONEMPTY);
    // A shortcut without a place for the words is a bookmark; one of the
    // browser's own pages or of an extension would not work here.
    if (engine.name.empty() || engine.keyword.empty() ||
        !engine.url.contains("{searchTerms}") ||
        !(engine.url.starts_with("https://") ||
          engine.url.starts_with("http://"))) {
      continue;
    }
    result.engines.push_back(std::move(engine));
  }
  if (!row.Succeeded() && result.engines.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

std::vector<ImportableExtension> ReadChromiumExtensions(
    const base::FilePath& profile) {
  std::map<std::string, std::string> names;
  for (const char* file : {"Secure Preferences", "Preferences"}) {
    std::optional<base::DictValue> prefs = ReadJson(profile.Append(file));
    const base::DictValue* settings =
        prefs ? prefs->FindDictByDottedPath("extensions.settings") : nullptr;
    if (!settings) {
      continue;
    }
    for (auto [id, value] : *settings) {
      if (!IsExtensionId(id) || !value.is_dict() || names.contains(id)) {
        continue;
      }
      const base::DictValue& extension = value.GetDict();
      // Not the ones built into the browser, set by a company, loaded from a
      // folder, or from another store (Edge's, Opera's).
      if (extension.FindInt("location").value_or(0) != kInstalledFromStore ||
          !extension.FindBool("from_webstore").value_or(false)) {
        continue;
      }
      const std::string* path = extension.FindString("path");
      if (!path || path->empty()) {
        continue;
      }
      const base::FilePath relative(*path);
      if (relative.IsAbsolute() || relative.ReferencesParent()) {
        continue;
      }
      const base::FilePath folder =
          profile.Append("Extensions").Append(relative);
      std::optional<base::DictValue> manifest =
          ReadJson(folder.Append("manifest.json"));
      // A theme or an old "app" does not matter here.
      if (!manifest || manifest->contains("theme") ||
          manifest->contains("app")) {
        continue;
      }
      std::string name = ExtensionName(*manifest, folder);
      names.emplace(id, name.empty() ? id : std::move(name));
    }
  }
  std::vector<ImportableExtension> extensions;
  for (auto& [id, name] : names) {
    extensions.push_back({id, std::move(name)});
  }
  std::ranges::sort(extensions, [](const ImportableExtension& a,
                                   const ImportableExtension& b) {
    return base::CompareCaseInsensitiveASCII(a.name, b.name) < 0;
  });
  return extensions;
}

std::string WebStoreUrl(const std::string& extension_id) {
  return "https://chromewebstore.google.com/detail/" + extension_id;
}

}  // namespace bro::importer
