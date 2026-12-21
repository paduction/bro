#include "bro/browser/import/mozilla_data.h"

#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "bro/browser/import/nss_test_data.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

class MozillaDataTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(profile_.CreateUniqueTempDir());
    ASSERT_TRUE(db_.Open(profile_.GetPath().Append("places.sqlite")));
    ASSERT_TRUE(db_.Execute(
        "CREATE TABLE moz_places(id INTEGER PRIMARY KEY, url LONGVARCHAR, "
        "title LONGVARCHAR, visit_count INTEGER, hidden INTEGER, typed "
        "INTEGER)"));
    ASSERT_TRUE(db_.Execute(
        "INSERT INTO moz_places VALUES "
        "(1, 'https://a.example/', 'A', 3, 0, 1), "
        "(2, 'https://b.example/', NULL, 1, 0, 0), "
        "(3, 'https://hidden.example/', 'H', 1, 1, 0), "
        "(4, 'place:sort=8', 'Les plus visités', 0, 0, 0)"));
  }

  base::ScopedTempDir profile_;
  sql::Database db_{sql::DatabaseOptions(), sql::Database::Tag("Test")};
};

TEST_F(MozillaDataTest, History) {
  const base::Time now = base::Time::Now();
  ASSERT_TRUE(db_.Execute(
      "CREATE TABLE moz_historyvisits(id INTEGER PRIMARY KEY, place_id "
      "INTEGER, visit_date INTEGER, visit_type INTEGER)"));
  auto visit = [&](int place, base::Time time, int type) {
    sql::Statement insert(db_.GetUniqueStatement(
        "INSERT INTO moz_historyvisits(place_id, visit_date, visit_type) "
        "VALUES (?, ?, ?)"));
    insert.BindInt(0, place);
    insert.BindInt64(1, (time - base::Time::UnixEpoch()).InMicroseconds());
    insert.BindInt(2, type);
    ASSERT_TRUE(insert.Run());
  };
  visit(1, now - base::Days(3), 1);
  visit(2, now - base::Days(1), 2);
  // Too old, hidden, inside a page, a download.
  visit(1, now - base::Days(100), 1);
  visit(3, now, 1);
  visit(1, now, 8);
  visit(1, now, 7);
  // Read while the browser holds the file open, as here.
  const ImportedHistory history =
      ReadMozillaHistory(profile_.GetPath(), now - base::Days(90));
  EXPECT_EQ(ReadStatus::kOk, history.status);
  ASSERT_EQ(2u, history.visits.size());
  EXPECT_EQ("https://b.example/", history.visits[0].url.spec());
  EXPECT_TRUE(history.visits[0].title.empty());
  EXPECT_EQ(u"A", history.visits[1].title);
  EXPECT_EQ(3, history.visits[1].visit_count);
}

TEST_F(MozillaDataTest, Bookmarks) {
  ASSERT_TRUE(db_.Execute(
      "CREATE TABLE moz_bookmarks(id INTEGER PRIMARY KEY, type INTEGER, fk "
      "INTEGER, parent INTEGER, position INTEGER, title LONGVARCHAR, guid "
      "TEXT)"));
  ASSERT_TRUE(db_.Execute(
      "INSERT INTO moz_bookmarks VALUES "
      "(1, 2, NULL, 0, 0, '', 'root________'), "
      "(2, 2, NULL, 1, 0, 'menu', 'menu________'), "
      "(3, 2, NULL, 1, 1, 'toolbar', 'toolbar_____'), "
      "(4, 2, NULL, 1, 2, 'tags', 'tags________'), "
      "(10, 1, 1, 3, 1, 'Second', 'bookmark0001'), "
      "(11, 2, NULL, 3, 0, 'Dossier', 'bookmark0002'), "
      "(12, 1, 2, 11, 0, NULL, 'bookmark0003'), "
      "(13, 1, 4, 3, 2, 'Requête', 'bookmark0004'), "
      "(14, 2, NULL, 3, 3, 'Vide', 'bookmark0005'), "
      "(15, 1, 1, 2, 0, 'Au menu', 'bookmark0006'), "
      "(16, 2, NULL, 4, 0, 'étiquette', 'bookmark0007'), "
      "(17, 1, 1, 16, 0, NULL, 'bookmark0008')"));
  const ImportedBookmarks bookmarks =
      ReadMozillaBookmarks(profile_.GetPath());
  EXPECT_EQ(ReadStatus::kOk, bookmarks.status);
  // The toolbar's, in order, then the menu's folder; not the labels.
  ASSERT_EQ(3u, bookmarks.tree.size());
  ASSERT_TRUE(bookmarks.tree[0].is_folder());
  ASSERT_EQ(1u, bookmarks.tree[0].children.size());
  EXPECT_EQ("b.example", bookmarks.tree[0].children[0].title);
  EXPECT_EQ("Second", bookmarks.tree[1].title);
  ASSERT_TRUE(bookmarks.tree[2].is_folder());
  ASSERT_EQ(1u, bookmarks.tree[2].children.size());
  EXPECT_EQ("Au menu", bookmarks.tree[2].children[0].title);
}

// A key4.db without a primary password, or with one.
void WriteKeys(const base::FilePath& profile, const char* check) {
  auto hex = [](const char* text) {
    std::vector<uint8_t> bytes;
    CHECK(base::HexStringToBytes(text, &bytes));
    return bytes;
  };
  sql::Database db{sql::DatabaseOptions(), sql::Database::Tag("Test")};
  ASSERT_TRUE(db.Open(profile.Append("key4.db")));
  ASSERT_TRUE(db.Execute("CREATE TABLE metaData(id, item1, item2)"));
  ASSERT_TRUE(db.Execute("CREATE TABLE nssPrivate(id, a11, a102)"));
  sql::Statement password(
      db.GetUniqueStatement("INSERT INTO metaData VALUES ('password', ?, ?)"));
  password.BindBlob(0, hex(nss_test::kSalt));
  password.BindBlob(1, hex(check));
  ASSERT_TRUE(password.Run());
  sql::Statement key(
      db.GetUniqueStatement("INSERT INTO nssPrivate VALUES (1, ?, ?)"));
  key.BindBlob(0, hex(nss_test::kWrappedAes));
  key.BindBlob(1, hex(nss_test::kAesId));
  ASSERT_TRUE(key.Run());
}

TEST_F(MozillaDataTest, Logins) {
  const base::FilePath& profile = profile_.GetPath();
  EXPECT_EQ(ReadStatus::kMissing, ReadMozillaLogins(profile).status);
  const std::string text = nss_test::kAesText;
  auto login = [&](const std::string& site, const std::string& more,
                   const std::string& password) {
    return "{\"hostname\": \"" + site + "\", \"encryptedUsername\": \"" +
           text + "\", \"encryptedPassword\": \"" + password + "\"" + more +
           "}";
  };
  ASSERT_TRUE(base::WriteFile(
      profile.Append("logins.json"),
      "{\"logins\": [" +
          login("https://a.example",
                ", \"httpRealm\": null, \"formSubmitURL\": "
                "\"https://a.example/ok\", \"usernameField\": \"\\ud83d\", "
                "\"timeCreated\": 1700000000000",
                text) +
          "," +
          login("https://b.example:8443", ", \"httpRealm\": \"Zone\"", text) +
          "," + login("ftp://c.example", "", text) + "," +
          login("https://d.example", "", "AAAA") + "," +
          login("chrome://FirefoxAccounts", "", text) + ", 3]}"));
  // Without its keys.
  EXPECT_EQ(ReadStatus::kUnreadable, ReadMozillaLogins(profile).status);

  WriteKeys(profile, nss_test::kCheck);
  const ImportedLogins logins = ReadMozillaLogins(profile);
  EXPECT_EQ(ReadStatus::kOk, logins.status);
  EXPECT_EQ(1u, logins.ignored);
  EXPECT_EQ(1u, logins.undecrypted);
  ASSERT_EQ(2u, logins.logins.size());
  EXPECT_EQ(u"motdepasse-é", logins.logins[0].username);
  EXPECT_EQ(u"motdepasse-é", logins.logins[0].password);
  EXPECT_EQ("https://a.example/", logins.logins[0].signon_realm);
  EXPECT_EQ("https://a.example/ok", logins.logins[0].action.spec());
  EXPECT_EQ(0, logins.logins[0].scheme);
  EXPECT_EQ(base::Time::UnixEpoch() + base::Seconds(1700000000),
            logins.logins[0].created);
  EXPECT_TRUE(logins.logins[0].last_used.is_null());
  // Asked by the browser's window: the server's name for the place.
  EXPECT_EQ("https://b.example:8443/Zone", logins.logins[1].signon_realm);
  EXPECT_EQ(1, logins.logins[1].scheme);
}

TEST_F(MozillaDataTest, LoginsBehindAPrimaryPassword) {
  const base::FilePath& profile = profile_.GetPath();
  WriteKeys(profile, nss_test::kLockedCheck);
  // Firefox's own account is nothing to import.
  ASSERT_TRUE(base::WriteFile(
      profile.Append("logins.json"),
      R"({"logins": [{"hostname": "chrome://FirefoxAccounts"}]})"));
  EXPECT_EQ(ReadStatus::kMissing, ReadMozillaLogins(profile).status);
  ASSERT_TRUE(
      base::WriteFile(profile.Append("logins.json"),
                      R"({"logins": [{"hostname": "https://a.example"}]})"));
  const ImportedLogins logins = ReadMozillaLogins(profile);
  EXPECT_EQ(ReadStatus::kLocked, logins.status);
  EXPECT_TRUE(logins.logins.empty());
}

TEST_F(MozillaDataTest, LoginsOfAnotherFormat) {
  ASSERT_TRUE(
      base::WriteFile(profile_.GetPath().Append("logins.json"), "{\"a\": 1}"));
  EXPECT_EQ(ReadStatus::kUnreadable,
            ReadMozillaLogins(profile_.GetPath()).status);
}

// In seconds then in milliseconds; read while the browser is open, the
// cookies still in its journal.
TEST_F(MozillaDataTest, Cookies) {
  const int64_t now = base::Time::Now().InMillisecondsSinceUnixEpoch();
  const int64_t day = base::Days(1).InMilliseconds();
  for (const auto& [version, unit] : {std::pair(12, 1000), std::pair(16, 1)}) {
    base::ScopedTempDir profile;
    ASSERT_TRUE(profile.CreateUniqueTempDir());
    sql::Database db{sql::DatabaseOptions().set_wal_mode(true),
                     sql::Database::Tag("Test")};
    ASSERT_TRUE(db.Open(profile.GetPath().Append("cookies.sqlite")));
    const std::string set_version =
        "PRAGMA user_version = " + base::NumberToString(version);
    ASSERT_TRUE(db.Execute(set_version));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE moz_cookies(originAttributes TEXT, name TEXT, value "
        "TEXT, host TEXT, path TEXT, expiry INTEGER, isSecure INTEGER, "
        "isHttpOnly INTEGER, sameSite INTEGER, schemeMap INTEGER)"));
    auto cookie = [&](const char* attributes, const char* name, int64_t expiry,
                      bool secure, int same_site) {
      sql::Statement insert(db.GetUniqueStatement(
          "INSERT INTO moz_cookies VALUES (?, ?, 'valeur', '.a.example', '/', "
          "?, ?, 1, ?, 2)"));
      insert.BindString(0, attributes);
      insert.BindString(1, name);
      insert.BindInt64(2, expiry / unit);
      insert.BindBool(3, secure);
      insert.BindInt(4, same_site);
      ASSERT_TRUE(insert.Run());
    };
    cookie("", "lax", now + 30 * day, true, 1);
    cookie("", "fini", now - day, true, 1);
    cookie("", "none", now + 30 * day, true, 0);
    cookie("", "sans", now + 30 * day, false, 0);
    cookie("", "non dit", now + 30 * day, true, 256);
    cookie("^userContextId=2", "boite", now + 30 * day, true, 1);
    if (version == 16) {
      cookie("^partitionKey=%28https%2Cb.example%29", "dedans", now + 30 * day,
             true, 0);
    }
    const ImportedCookies cookies = ReadMozillaCookies(profile.GetPath());
    EXPECT_EQ(ReadStatus::kOk, cookies.status);
    EXPECT_TRUE(cookies.containers);
    EXPECT_EQ(version == 16, cookies.partitioned);
    ASSERT_EQ(4u, cookies.cookies.size());
    EXPECT_EQ("lax", cookies.cookies[0].name);
    EXPECT_EQ("valeur", cookies.cookies[0].value);
    EXPECT_EQ(".a.example", cookies.cookies[0].host_key);
    EXPECT_TRUE(cookies.cookies[0].from_https);
    EXPECT_LT((cookies.cookies[0].expires -
               base::Time::FromMillisecondsSinceUnixEpoch(now + 30 * day))
                  .magnitude(),
              base::Seconds(2));
    EXPECT_EQ(1, cookies.cookies[0].same_site);
    EXPECT_EQ(0, cookies.cookies[1].same_site);
    EXPECT_EQ(-1, cookies.cookies[2].same_site);
    EXPECT_EQ(-1, cookies.cookies[3].same_site);
  }
}

TEST_F(MozillaDataTest, UnknownFormat) {
  // No visits nor bookmarks in this one.
  EXPECT_EQ(ReadStatus::kUnreadable,
            ReadMozillaHistory(profile_.GetPath(), base::Time()).status);
  EXPECT_EQ(ReadStatus::kUnreadable,
            ReadMozillaBookmarks(profile_.GetPath()).status);
  EXPECT_EQ(
      ReadStatus::kMissing,
      ReadMozillaBookmarks(profile_.GetPath().Append("ailleurs")).status);
}

}  // namespace
}  // namespace bro::importer
