#include "bro/browser/import/chromium_data.h"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/check.h"
#include "base/containers/extend.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_view_util.h"
#include "base/time/time.h"
#include "bro/browser/import/safe_storage.h"
#include "crypto/aes_cbc.h"
#include "crypto/hash.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

constexpr char kSecret[] = "secret-de-test";
// The key Chromium derives from it (computed apart, with Python's hashlib).
constexpr char kKey[] = "a52b67aae88f4f4a8a73efe6d4ebd240";
constexpr int kLink = 0x30000000;

std::vector<uint8_t> Encrypt(std::string_view plain) {
  std::vector<uint8_t> key;
  CHECK(base::HexStringToBytes(kKey, &key));
  std::array<uint8_t, crypto::aes_cbc::kBlockSize> iv;
  iv.fill(' ');
  std::vector<uint8_t> result = {'v', '1', '0'};
  base::Extend(result, crypto::aes_cbc::Encrypt(key, iv,
                                                base::as_byte_span(plain)));
  return result;
}

int64_t ToInt(base::Time time) {
  return time.ToDeltaSinceWindowsEpoch().InMicroseconds();
}

class ChromiumDataTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(profile_.CreateUniqueTempDir()); }

  const base::FilePath& profile() { return profile_.GetPath(); }

  // A new database in the profile.
  std::unique_ptr<sql::Database> Create(const char* name) {
    auto db = std::make_unique<sql::Database>(sql::DatabaseOptions(),
                                              sql::Database::Tag("Test"));
    CHECK(db->Open(profile().Append(name)));
    return db;
  }

  base::ScopedTempDir profile_;
};

TEST_F(ChromiumDataTest, History) {
  const base::Time now = base::Time::Now();
  {
    auto db = Create("History");
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE urls(id INTEGER PRIMARY KEY, url LONGVARCHAR, title "
        "LONGVARCHAR, visit_count INTEGER, typed_count INTEGER, "
        "last_visit_time INTEGER, hidden INTEGER)"));
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE visits(id INTEGER PRIMARY KEY, url INTEGER, visit_time "
        "INTEGER, transition INTEGER)"));
    ASSERT_TRUE(db->Execute(
        "INSERT INTO urls VALUES "
        "(1, 'https://lea:secret@a.example/', 'A', 7, 2, 0, 0), "
        "(2, 'https://b.example/', 'B', 1, 0, 0, 0), "
        "(3, 'chrome://settings/', 'S', 1, 0, 0, 0), "
        "(4, 'https://hidden.example/', 'H', 1, 0, 0, 1)"));
    auto visit = [&](int url, base::Time time, int transition) {
      sql::Statement insert(db->GetUniqueStatement(
          "INSERT INTO visits(url, visit_time, transition) VALUES (?, ?, ?)"));
      insert.BindInt(0, url);
      insert.BindInt64(1, ToInt(time));
      insert.BindInt(2, transition);
      ASSERT_TRUE(insert.Run());
    };
    visit(1, now - base::Days(2), kLink);
    visit(1, now - base::Days(1), kLink);
    visit(2, now - base::Hours(1), kLink);
    // Too old, not a web page, hidden, a frame, a redirect's start.
    visit(2, now - base::Days(100), kLink);
    visit(3, now, kLink);
    visit(4, now, kLink);
    visit(2, now, kLink | 3);
    visit(2, now, 0x10000000);
  }
  const ImportedHistory history =
      ReadChromiumHistory(profile(), now - base::Days(90));
  EXPECT_EQ(ReadStatus::kOk, history.status);
  ASSERT_EQ(3u, history.visits.size());
  EXPECT_EQ("https://b.example/", history.visits[0].url.spec());
  // Without the name and password of its address.
  EXPECT_EQ("https://a.example/", history.visits[1].url.spec());
  EXPECT_EQ(u"A", history.visits[1].title);
  EXPECT_EQ(7, history.visits[1].visit_count);
  EXPECT_EQ(2, history.visits[1].typed_count);
  EXPECT_EQ(ToInt(now - base::Days(1)), ToInt(history.visits[1].time));
  EXPECT_EQ(ToInt(now - base::Days(2)), ToInt(history.visits[2].time));
}

TEST_F(ChromiumDataTest, Logins) {
  {
    auto db = Create("Login Data");
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE logins(origin_url VARCHAR, action_url VARCHAR, "
        "username_element VARCHAR, username_value VARCHAR, password_element "
        "VARCHAR, password_value BLOB, signon_realm VARCHAR, date_created "
        "INTEGER, blacklisted_by_user INTEGER, scheme INTEGER)"));
    auto login = [&](const char* url, const char* name,
                     const std::vector<uint8_t>& password, bool blocked) {
      sql::Statement insert(db->GetUniqueStatement(
          "INSERT INTO logins VALUES (?, '', 'user', ?, 'pass', ?, ?, 1000000, "
          "?, 0)"));
      insert.BindString(0, url);
      insert.BindString(1, name);
      insert.BindBlob(2, password);
      insert.BindString(3, url);
      insert.BindBool(4, blocked);
      ASSERT_TRUE(insert.Run());
    };
    login("https://a.example/", "léa", Encrypt("motdepasse-é"), false);
    login("https://never.example/", "", {}, true);
    login("https://b.example/", "lea", {'v', '1', '0', 1, 2, 3}, false);
    login("android://x@com.example/", "lea", Encrypt("x"), false);
  }
  const ImportedLogins logins =
      ReadChromiumLogins(profile(), SafeStorageKey(kSecret));
  EXPECT_EQ(ReadStatus::kOk, logins.status);
  // An app's, and one encrypted with another key.
  EXPECT_EQ(1u, logins.ignored);
  EXPECT_EQ(1u, logins.undecrypted);
  ASSERT_EQ(1u, logins.logins.size());
  EXPECT_EQ(u"léa", logins.logins[0].username);
  EXPECT_EQ(u"motdepasse-é", logins.logins[0].password);
  EXPECT_EQ("https://a.example/", logins.logins[0].signon_realm);
  EXPECT_TRUE(logins.logins[0].last_used.is_null());
}

TEST_F(ChromiumDataTest, Cookies) {
  const base::Time now = base::Time::Now();
  {
    auto db = Create("Cookies");
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE meta(key LONGVARCHAR PRIMARY KEY, value LONGVARCHAR)"));
    ASSERT_TRUE(db->Execute("INSERT INTO meta VALUES ('version', '24')"));
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE cookies(host_key TEXT, top_frame_site_key TEXT, name "
        "TEXT, value TEXT, encrypted_value BLOB, path TEXT, expires_utc "
        "INTEGER, is_secure INTEGER, is_httponly INTEGER, samesite INTEGER, "
        "priority INTEGER, source_scheme INTEGER)"));
    // `hashed_for`: the host whose hash comes before the value.
    auto cookie = [&](const char* host, const char* inside, const char* name,
                      std::string_view hashed_for, base::Time expires) {
      const auto hash = crypto::hash::Sha256(hashed_for);
      std::string plain(
          base::as_string_view(base::span<const uint8_t>(hash)));
      plain += "valeur";
      sql::Statement insert(db->GetUniqueStatement(
          "INSERT INTO cookies VALUES (?, ?, ?, '', ?, '/', ?, 1, 1, 2, 1, "
          "2)"));
      insert.BindString(0, host);
      insert.BindString(1, inside);
      insert.BindString(2, name);
      insert.BindBlob(3, Encrypt(plain));
      insert.BindInt64(4, expires.is_null() ? 0 : ToInt(expires));
      ASSERT_TRUE(insert.Run());
    };
    cookie("a.example", "", "session", "a.example", base::Time());
    cookie(".b.example", "", "jeton", ".b.example", now + base::Days(30));
    cookie(".b.example", "", "fini", ".b.example", now - base::Days(1));
    cookie(".b.example", "", "volé", "autre.example", now + base::Days(30));
    cookie(".c.example", "https://a.example", "dedans", ".c.example",
           now + base::Days(30));
  }
  const ImportedCookies cookies =
      ReadChromiumCookies(profile(), SafeStorageKey(kSecret));
  EXPECT_EQ(ReadStatus::kOk, cookies.status);
  EXPECT_EQ(std::set<std::string>{"b.example"}, cookies.undecrypted_sites);
  EXPECT_TRUE(cookies.partitioned);
  ASSERT_EQ(2u, cookies.cookies.size());
  EXPECT_EQ("session", cookies.cookies[0].name);
  EXPECT_EQ("valeur", cookies.cookies[0].value);
  EXPECT_TRUE(cookies.cookies[0].expires.is_null());
  EXPECT_EQ("jeton", cookies.cookies[1].name);
  EXPECT_EQ(".b.example", cookies.cookies[1].host_key);
  EXPECT_TRUE(cookies.cookies[1].secure);
  EXPECT_TRUE(cookies.cookies[1].from_https);
  EXPECT_EQ(2, cookies.cookies[1].same_site);
}

TEST_F(ChromiumDataTest, CookiesOfTheNetworkFolder) {
  ASSERT_TRUE(base::CreateDirectory(profile().Append("Network")));
  // The old one, left behind.
  ASSERT_TRUE(base::WriteFile(profile().Append("Cookies"), "x"));
  {
    auto db = Create("Network/Cookies");
    // Before the host's hash, and before cookies inside other sites.
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE cookies(host_key TEXT, name TEXT, value TEXT, "
        "encrypted_value BLOB, path TEXT, expires_utc INTEGER, is_secure "
        "INTEGER, is_httponly INTEGER, samesite INTEGER, priority INTEGER)"));
    sql::Statement insert(db->GetUniqueStatement(
        "INSERT INTO cookies VALUES ('a.example', 'n', '', ?, '/', 0, 1, 1, "
        "-1, 1)"));
    insert.BindBlob(0, Encrypt("ancien"));
    ASSERT_TRUE(insert.Run());
  }
  const ImportedCookies cookies =
      ReadChromiumCookies(profile(), SafeStorageKey(kSecret));
  EXPECT_EQ(ReadStatus::kOk, cookies.status);
  EXPECT_FALSE(cookies.partitioned);
  ASSERT_EQ(1u, cookies.cookies.size());
  EXPECT_EQ("ancien", cookies.cookies[0].value);
}

TEST_F(ChromiumDataTest, SearchEngines) {
  EXPECT_EQ(ReadStatus::kMissing,
            ReadChromiumSearchEngines(profile()).status);
  {
    auto db = Create("Web Data");
    ASSERT_TRUE(db->Execute(
        "CREATE TABLE keywords(id INTEGER PRIMARY KEY, short_name VARCHAR, "
        "keyword VARCHAR, url VARCHAR, safe_for_autoreplace INTEGER, "
        "prepopulate_id INTEGER, is_active INTEGER, starter_pack_id INTEGER, "
        "created_by_policy INTEGER, input_encodings VARCHAR)"));
    // The browser's, the user's (turned on, made before that existed), one
    // noted down on a site, one turned off, a page of the browser, a
    // company's, one without words to search.
    ASSERT_TRUE(db->Execute(
        "INSERT INTO keywords VALUES "
        "(1, 'G', 'g', 'https://g.example/{searchTerms}', 1, 1, 1, 0, 0, ''), "
        "(2, 'Wiki', 'w', 'https://w.example/{searchTerms}', 1, 0, 1, 0, 0, "
        "'UTF-8;latin1'), "
        "(3, 'Code', 'c', 'https://c.example/{searchTerms}', 0, 0, 0, 0, 0, "
        "''), "
        "(4, 'Vu', 'v', 'https://v.example/{searchTerms}', 1, 0, 0, 0, 0, ''), "
        "(5, 'Off', 'o', 'https://o.example/{searchTerms}', 0, 0, 2, 0, 0, "
        "''), "
        "(6, 'H', '@h', 'chrome://history/{searchTerms}', 0, 0, 1, 2, 0, ''), "
        "(7, 'E', 'e', 'https://e.example/{searchTerms}', 0, 0, 1, 0, 1, ''), "
        "(8, 'S', 's', 'https://s.example/', 0, 0, 1, 0, 0, '')"));
  }
  const ImportedSearchEngines read = ReadChromiumSearchEngines(profile());
  EXPECT_EQ(ReadStatus::kOk, read.status);
  ASSERT_EQ(2u, read.engines.size());
  EXPECT_EQ(u"Wiki", read.engines[0].name);
  EXPECT_EQ(u"w", read.engines[0].keyword);
  EXPECT_EQ("https://w.example/{searchTerms}", read.engines[0].url);
  EXPECT_EQ((std::vector<std::string>{"UTF-8", "latin1"}),
            read.engines[0].encodings);
  EXPECT_EQ(u"c", read.engines[1].keyword);
}

TEST_F(ChromiumDataTest, Extensions) {
  const std::string id(32, 'a');
  const std::string built_in(32, 'b');
  const std::string edge(32, 'c');
  ASSERT_TRUE(base::WriteFile(
      profile().Append("Secure Preferences"),
      "{\"extensions\": {\"settings\": {"
      "\"" + id + "\": {\"location\": 1, \"from_webstore\": true, "
      "\"path\": \"" + id + "/1.0_0\"},"
      "\"" + built_in + "\": {\"location\": 5, \"from_webstore\": true, "
      "\"path\": \"" + built_in + "/1.0_0\"},"
      "\"" + edge + "\": {\"location\": 1, \"from_webstore\": false, "
      "\"path\": \"" + edge + "/1.0_0\"},"
      "\"pas-un-identifiant\": {\"location\": 1, \"from_webstore\": true, "
      "\"path\": \"../../x\"}}}}"));
  const base::FilePath folder =
      profile().Append("Extensions").Append(id).Append("1.0_0");
  ASSERT_TRUE(base::CreateDirectory(folder.Append("_locales/fr")));
  ASSERT_TRUE(base::WriteFile(
      folder.Append("manifest.json"),
      R"({"name": "__MSG_appName__", "default_locale": "fr"})"));
  ASSERT_TRUE(base::WriteFile(folder.Append("_locales/fr/messages.json"),
                              R"({"APPNAME": {"message": "Essai"}})"));
  const std::vector<ImportableExtension> extensions =
      ReadChromiumExtensions(profile());
  ASSERT_EQ(1u, extensions.size());
  EXPECT_EQ(id, extensions[0].id);
  EXPECT_EQ("Essai", extensions[0].name);
  EXPECT_EQ("https://chromewebstore.google.com/detail/" + id,
            WebStoreUrl(id));
}

TEST_F(ChromiumDataTest, DamagedOrMissingFiles) {
  const SafeStorageKey key(kSecret);
  EXPECT_EQ(ReadStatus::kMissing,
            ReadChromiumHistory(profile(), base::Time()).status);
  EXPECT_EQ(ReadStatus::kMissing, ReadChromiumLogins(profile(), key).status);
  EXPECT_EQ(ReadStatus::kMissing, ReadChromiumCookies(profile(), key).status);
  EXPECT_TRUE(ReadChromiumExtensions(profile()).empty());
  for (const char* file : {"History", "Login Data", "Cookies"}) {
    ASSERT_TRUE(base::WriteFile(profile().Append(file),
                                std::string(5000, 'x')));
  }
  ASSERT_TRUE(base::WriteFile(profile().Append("Preferences"), "{"));
  EXPECT_EQ(ReadStatus::kUnreadable,
            ReadChromiumHistory(profile(), base::Time()).status);
  EXPECT_EQ(ReadStatus::kUnreadable, ReadChromiumLogins(profile(), key).status);
  EXPECT_EQ(ReadStatus::kUnreadable,
            ReadChromiumCookies(profile(), key).status);
  EXPECT_TRUE(ReadChromiumExtensions(profile()).empty());
}

}  // namespace
}  // namespace bro::importer
