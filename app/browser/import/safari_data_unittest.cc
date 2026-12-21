#include "bro/browser/import/safari_data.h"

#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/zlib/google/zip.h"

namespace bro::importer {
namespace {

constexpr char kBookmarks[] = R"html(<!DOCTYPE NETSCAPE-Bookmark-file-1>
<HTML><Title>Signets</Title><H1>Signets</H1>
<DT><H3 FOLDED>Favoris</H3>
<DL><p>
  <DT><A HREF="https://a.example/?x=1&amp;y=2">A &amp; B</A>
  <DT><H3>Vide</H3>
  <DL><p></DL><p>
  <DT><H3>Dedans</H3>
  <DL><p>
    <DT><A HREF="https://b.example/" ICON="data:,x"></A>
    <DT><A HREF="javascript:alert(1)">Script</A>
  </DL><p>
</DL><p>
<DT><H3 FOLDED id="com.apple.ReadingList">Liste de lecture</H3>
<DL><p><DT><A HREF="https://later.example/">Plus tard</A></DL><p>
</HTML>)html";

constexpr char kPasswords[] =
    "Title,URL,Username,Password,Notes,OTPAuth\n"
    "A,https://a.example/login?x=1,léa,\"mot,de passe\",,\n"
    "B,https://b.example/,lea,,,\n"
    "C,pas une adresse,lea,x,,\n";

TEST(SafariDataTest, BookmarksHtml) {
  const ImportedBookmarks bookmarks = ParseBookmarksHtml(kBookmarks);
  EXPECT_EQ(ReadStatus::kOk, bookmarks.status);
  // Its favorites only: no empty folder, script nor reading list.
  ASSERT_EQ(1u, bookmarks.tree.size());
  EXPECT_EQ("Favoris", bookmarks.tree[0].title);
  ASSERT_EQ(2u, bookmarks.tree[0].children.size());
  EXPECT_EQ("A & B", bookmarks.tree[0].children[0].title);
  EXPECT_EQ("https://a.example/?x=1&y=2", bookmarks.tree[0].children[0].url);
  const spaces::PinnedEntry& inside = bookmarks.tree[0].children[1];
  EXPECT_EQ("Dedans", inside.title);
  ASSERT_EQ(1u, inside.children.size());
  EXPECT_EQ("b.example", inside.children[0].title);
}

TEST(SafariDataTest, ChromesBookmarksHtml) {
  // Its lists are in a list of the document's.
  const ImportedBookmarks bookmarks = ParseBookmarksHtml(
      "<DL><p><DT><H3 PERSONAL_TOOLBAR_FOLDER=\"true\">Barre</H3><DL><p>"
      "<DT><A HREF=\"https://a.example/\">A</A></DL><p></DL><p>");
  ASSERT_EQ(1u, bookmarks.tree.size());
  EXPECT_EQ("Barre", bookmarks.tree[0].title);
}

TEST(SafariDataTest, DamagedBookmarksHtml) {
  EXPECT_EQ(ReadStatus::kUnreadable, ParseBookmarksHtml("").status);
  EXPECT_EQ(ReadStatus::kUnreadable, ParseBookmarksHtml("\xFF\xFE").status);
  EXPECT_EQ(ReadStatus::kUnreadable,
            ParseBookmarksHtml("<p>Une page</p></DL></DL><A HREF=\"").status);
  // Cut short: what was read stays.
  EXPECT_EQ(1u, ParseBookmarksHtml("<H3>F</H3><DL><A HREF=\"https://a.example/"
                                   "\">A</A><A HR")
                    .tree.size());
  // Folders without end.
  std::string deep;
  for (int i = 0; i < 1000; ++i) {
    deep += "<H3>F</H3><DL><A HREF=\"https://a.example/\">A</A>";
  }
  EXPECT_EQ(ReadStatus::kUnreadable, ParseBookmarksHtml(deep).status);
}

TEST(SafariDataTest, PasswordsCsv) {
  const ImportedLogins logins = ParsePasswordsCsv(kPasswords);
  EXPECT_EQ(ReadStatus::kOk, logins.status);
  EXPECT_EQ(2u, logins.ignored);
  ASSERT_EQ(1u, logins.logins.size());
  EXPECT_EQ("https://a.example/", logins.logins[0].signon_realm);
  EXPECT_EQ(u"léa", logins.logins[0].username);
  EXPECT_EQ(u"mot,de passe", logins.logins[0].password);
  EXPECT_EQ(ReadStatus::kUnreadable, ParsePasswordsCsv("a,b\n1,2\n").status);
}

TEST(SafariDataTest, HistoryJson) {
  const base::Time now = base::Time::Now();
  auto page = [&](const std::string& url, base::Time time) {
    return "{\"url\": \"" + url + "\", \"title\": \"T\", \"time_usec\": " +
           base::NumberToString(
               (time - base::Time::UnixEpoch()).InMicroseconds()) +
           "}";
  };
  const ImportedHistory history = ParseSafariHistoryJson(
      "{\"history\": [" + page("https://a.example/", now - base::Days(5)) +
          ", " + page("https://b.example/", now - base::Days(1)) + ", " +
          page("https://old.example/", now - base::Days(100)) + ", {}, 3]}",
      now - base::Days(90));
  EXPECT_EQ(ReadStatus::kOk, history.status);
  ASSERT_EQ(2u, history.visits.size());
  EXPECT_EQ("https://b.example/", history.visits[0].url.spec());
  EXPECT_EQ(ReadStatus::kUnreadable,
            ParseSafariHistoryJson("[]", base::Time()).status);
}

TEST(SafariDataTest, HistoryDatabase) {
  base::ScopedTempDir folder;
  ASSERT_TRUE(folder.CreateUniqueTempDir());
  const base::Time now = base::Time::Now();
  EXPECT_EQ(ReadStatus::kMissing,
            ReadSafariHistory(folder.GetPath(), now).status);
  {
    sql::Database db(sql::DatabaseOptions(), sql::Database::Tag("Test"));
    ASSERT_TRUE(db.Open(folder.GetPath().Append("History.db")));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE history_items(id INTEGER PRIMARY KEY, url TEXT, "
        "visit_count INTEGER)"));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE history_visits(id INTEGER PRIMARY KEY, history_item "
        "INTEGER, visit_time REAL, title TEXT, load_successful BOOLEAN)"));
    ASSERT_TRUE(db.Execute(
        "INSERT INTO history_items VALUES (1, 'https://a.example/', 4)"));
    for (int loaded : {1, 0}) {
      sql::Statement insert(db.GetUniqueStatement(
          "INSERT INTO history_visits(history_item, visit_time, title, "
          "load_successful) VALUES (1, ?, 'A', ?)"));
      insert.BindDouble(0, (now - base::Hours(2)).ToCFAbsoluteTime());
      insert.BindInt(1, loaded);
      ASSERT_TRUE(insert.Run());
    }
  }
  const ImportedHistory history =
      ReadSafariHistory(folder.GetPath(), now - base::Days(90));
  EXPECT_EQ(ReadStatus::kOk, history.status);
  ASSERT_EQ(1u, history.visits.size());
  EXPECT_EQ(u"A", history.visits[0].title);
  EXPECT_LT((history.visits[0].time - (now - base::Hours(2))).magnitude(),
            base::Milliseconds(1));
}

// The archive and the folder it opens into give the same, whatever the
// files' names.
TEST(SafariDataTest, ExportedFiles) {
  base::ScopedTempDir temp;
  ASSERT_TRUE(temp.CreateUniqueTempDir());
  const base::FilePath folder = temp.GetPath().Append("Export");
  ASSERT_TRUE(base::CreateDirectory(folder));
  ASSERT_TRUE(base::WriteFile(folder.Append("Signets.html"), kBookmarks));
  ASSERT_TRUE(
      base::WriteFile(folder.Append("Mots de passe.csv"), kPasswords));
  ASSERT_TRUE(base::WriteFile(folder.Append("Historique.json"),
                              R"({"history": []})"));
  ASSERT_TRUE(base::WriteFile(folder.Append("Cartes.json"),
                              R"({"payment_cards": []})"));
  const base::FilePath archive = temp.GetPath().Append("Export.zip");
  ASSERT_TRUE(zip::Zip(folder, archive, /*include_hidden_files=*/false));
  for (const base::FilePath& path : {folder, archive}) {
    const ExportedFiles files = ReadExportedFiles(path);
    EXPECT_EQ(ReadStatus::kOk, files.status);
    EXPECT_EQ(kBookmarks, files.bookmarks_html);
    EXPECT_EQ(kPasswords, files.passwords_csv);
    EXPECT_EQ(R"({"history": []})", files.history_json);
  }
  EXPECT_EQ(kPasswords,
            ReadExportedFiles(folder.Append("Mots de passe.csv"))
                .passwords_csv);
  const base::FilePath damaged = temp.GetPath().Append("Abîmé.zip");
  ASSERT_TRUE(base::WriteFile(damaged, "PK pas une archive"));
  EXPECT_EQ(ReadStatus::kUnreadable, ReadExportedFiles(damaged).status);
  EXPECT_EQ(ReadStatus::kMissing,
            ReadExportedFiles(temp.GetPath().Append("rien.zip")).status);
}

}  // namespace
}  // namespace bro::importer
