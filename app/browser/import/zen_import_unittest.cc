#include "bro/browser/import/zen_import.h"

#include <optional>
#include <string>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "sql/database.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

// Two Spaces out of order, a folder in a folder, a split, an Essential, a tab
// of the day and an empty one; flags as booleans or text.
constexpr char kSession[] = R"({
  "spaces": [
    {"uuid": "{2}", "name": "Loisirs", "position": 2000},
    {"uuid": "{1}", "name": "Travail", "position": 1000,
     "theme": {"gradientColors": [{"c": [51, 102, 230]}]}}],
  "folders": [
    {"id": "f1", "name": "Projets"},
    {"id": "f2", "name": "Bro", "parentId": "f1"},
    {"id": "s1", "name": "", "parentId": "f1", "splitViewGroup": true}],
  "tabs": [
    {"zenWorkspace": "{1}", "pinned": true, "index": 2, "entries": [
        {"url": "https://old.example/", "title": "Old"},
        {"url": "https://a.example/", "title": "A"}]},
    {"zenWorkspace": "{1}", "pinned": true, "groupId": "f2",
     "zenStaticLabel": "Le plan", "index": 1,
     "_zenPinnedInitialState":
         {"entry": {"url": "https://plan.example/", "title": "Plan"}},
     "entries": [{"url": "https://plan.example/elsewhere", "title": "E"}]},
    {"zenWorkspace": "{1}", "pinned": true, "groupId": "s1",
     "entries": [{"url": "https://split.example/", "title": ""}]},
    {"zenWorkspace": "{1}", "pinned": true, "zenEssential": "true",
     "entries": [{"url": "https://mail.example/", "title": "Mail"}]},
    {"zenWorkspace": "{1}", "entries":
        [{"url": "https://today.example/", "title": "Today"}]},
    {"zenWorkspace": "{1}", "pinned": true, "zenIsEmpty": true,
     "entries": [{"url": "https://empty.example/"}]},
    {"zenWorkspace": "{2}", "pinned": true,
     "entries": [{"url": "about:config", "title": "C"}]}]
})";

TEST(ZenImportTest, Parses) {
  const std::optional<spaces::ArcImport> zen = ParseZenSession(kSession);
  ASSERT_TRUE(zen);
  ASSERT_EQ(2u, zen->spaces.size());
  EXPECT_EQ((std::vector<std::string>{"{1}", "{2}"}), zen->source_ids);
  EXPECT_EQ("Travail", zen->spaces[0].name);
  EXPECT_EQ(259, zen->spaces[0].hue);
  EXPECT_TRUE(zen->spaces[1].pinned.empty());

  const spaces::PinnedTree& pinned = zen->spaces[0].pinned;
  ASSERT_EQ(2u, pinned.size());
  EXPECT_EQ("https://a.example/", pinned[0].url);
  ASSERT_TRUE(pinned[1].is_folder());
  EXPECT_EQ("Projets", pinned[1].title);
  ASSERT_EQ(2u, pinned[1].children.size());
  ASSERT_TRUE(pinned[1].children[0].is_folder());
  EXPECT_EQ("Bro", pinned[1].children[0].title);
  ASSERT_EQ(1u, pinned[1].children[0].children.size());
  const spaces::PinnedEntry& plan = pinned[1].children[0].children[0];
  EXPECT_EQ("https://plan.example/", plan.url);
  EXPECT_EQ("Le plan", plan.title);
  EXPECT_TRUE(plan.renamed);
  // A split's tabs go to the folder around it.
  EXPECT_EQ("https://split.example/", pinned[1].children[1].url);
  EXPECT_EQ("split.example", pinned[1].children[1].title);

  ASSERT_EQ(1u, zen->favorites.size());
  EXPECT_EQ("https://mail.example/", zen->favorites[0].url);
}

TEST(ZenImportTest, InAWindowOfTheSession) {
  const auto zen = ParseZenSession(
      R"({"windows": [{"tabs": []}, {"spaces": [{"uuid": "{1}"}]}]})");
  ASSERT_TRUE(zen);
  EXPECT_EQ("Zen 1", zen->spaces[0].name);
}

TEST(ZenImportTest, FoldersInALoop) {
  const auto zen = ParseZenSession(R"({
    "spaces": [{"uuid": "{1}", "name": "S"}],
    "folders": [{"id": "a", "name": "A", "parentId": "b"},
                {"id": "b", "name": "B", "parentId": "a"}],
    "tabs": [{"zenWorkspace": "{1}", "pinned": true, "groupId": "a",
              "entries": [{"url": "https://a.example/"}]}]})");
  ASSERT_TRUE(zen);
  EXPECT_EQ(1u, zen->spaces[0].pinned.size());
}

// Before its session had them: two tables in places.sqlite.
TEST(ZenImportTest, OldTables) {
  base::ScopedTempDir profile;
  ASSERT_TRUE(profile.CreateUniqueTempDir());
  EXPECT_FALSE(ReadZenSpaces(profile.GetPath()));
  sql::Database db{sql::DatabaseOptions(), sql::Database::Tag("Test")};
  ASSERT_TRUE(db.Open(profile.GetPath().Append("places.sqlite")));
  // Firefox's own.
  EXPECT_FALSE(ReadZenSpaces(profile.GetPath()));
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE zen_workspaces(id INTEGER PRIMARY KEY, uuid TEXT, name "
      "TEXT, position INTEGER, theme_colors TEXT)"));
  ASSERT_TRUE(db.Execute(
      "INSERT INTO zen_workspaces VALUES (1, '{2}', 'Second', 2, NULL), "
      "(2, '{1}', 'Premier', 1, '[{\"c\": [51, 102, 230]}]')"));
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE zen_pins(id INTEGER PRIMARY KEY, uuid TEXT, title TEXT, "
      "url TEXT, workspace_uuid TEXT, position INTEGER, is_essential BOOLEAN, "
      "is_group BOOLEAN, edited_title BOOLEAN, folder_parent_uuid TEXT)"));
  ASSERT_TRUE(db.Execute(
      "INSERT INTO zen_pins VALUES "
      "(1, 'b', 'B', 'https://b.example/', '{1}', 3, 0, 0, 0, 'f'), "
      "(2, 'a', 'Mon A', 'https://a.example/', '{1}', 1, 0, 0, 1, NULL), "
      "(3, 'f', 'Dossier', NULL, '{1}', 2, 0, 1, 0, NULL), "
      "(4, 'e', 'E', 'https://e.example/', NULL, 4, 1, 0, 0, NULL)"));
  const std::optional<spaces::ArcImport> zen =
      ReadZenSpaces(profile.GetPath());
  ASSERT_TRUE(zen);
  ASSERT_EQ(2u, zen->spaces.size());
  EXPECT_EQ("Premier", zen->spaces[0].name);
  EXPECT_EQ(259, zen->spaces[0].hue);
  const spaces::PinnedTree& pinned = zen->spaces[0].pinned;
  ASSERT_EQ(2u, pinned.size());
  EXPECT_EQ("Mon A", pinned[0].title);
  EXPECT_TRUE(pinned[0].renamed);
  ASSERT_TRUE(pinned[1].is_folder());
  ASSERT_EQ(1u, pinned[1].children.size());
  EXPECT_EQ("https://b.example/", pinned[1].children[0].url);
  ASSERT_EQ(1u, zen->favorites.size());
  EXPECT_EQ("https://e.example/", zen->favorites[0].url);
}

// A title cut in the middle of an emoji.
TEST(ZenImportTest, DamagedText) {
  EXPECT_TRUE(ParseZenSession(
      R"({"spaces": [{"uuid": "{1}", "name": "S \ud83d"}]})"));
}

TEST(ZenImportTest, RejectsOtherFiles) {
  EXPECT_FALSE(ParseZenSession(""));
  EXPECT_FALSE(ParseZenSession("{}"));
  EXPECT_FALSE(ParseZenSession(R"({"spaces": [1, {"name": "x"}]})"));
  // Firefox's own session has no Spaces.
  EXPECT_FALSE(ParseZenSession(R"({"windows": [{"tabs": []}]})"));
}

}  // namespace
}  // namespace bro::importer
