#include "bro/browser/import/arc_archive.h"

#include <optional>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

// Arc's archive, cut down: two tabs (the older one first), a folder, and a
// page that is not on the web.
constexpr char kArchive[] = R"({"items": [
  "A1", {"archivedAt": 700000000, "reason": "auto",
         "source": {"space": {"_0": "S1"}},
         "sidebarItem": {"id": "A1", "title": null, "data": {"tab": {
             "savedURL": "https://a.example/", "savedTitle": "A"}}}},
  "A2", {"archivedAt": 700000100.5,
         "sidebarItem": {"id": "A2", "title": "Renommé", "data": {"tab": {
             "savedURL": "https://b.example/", "savedTitle": "B"}}}},
  "A3", {"archivedAt": 700000200,
         "sidebarItem": {"id": "A3", "title": "F", "data": {"list": {}}}},
  "A4", {"archivedAt": 700000300,
         "sidebarItem": {"id": "A4", "data": {"tab": {
             "savedURL": "arc://settings", "savedTitle": "S"}}}}
]})";

TEST(ArcArchiveTest, Parses) {
  const std::optional<std::vector<spaces::ArchivedTab>> tabs =
      ParseArcArchive(kArchive);
  ASSERT_TRUE(tabs);
  ASSERT_EQ(2u, tabs->size());
  EXPECT_EQ("https://b.example/", (*tabs)[0].url);
  EXPECT_EQ("Renommé", (*tabs)[0].title);
  EXPECT_TRUE((*tabs)[0].space_id.empty());
  EXPECT_EQ("A", (*tabs)[1].title);
  EXPECT_EQ("S1", (*tabs)[1].space_id);
  // 700000000 s after 2001: March 8th 2023.
  EXPECT_EQ(1678307200, (*tabs)[1].archived.InSecondsFSinceUnixEpoch());
}

TEST(ArcArchiveTest, RejectsOtherFiles) {
  EXPECT_FALSE(ParseArcArchive(""));
  EXPECT_FALSE(ParseArcArchive("[]"));
  EXPECT_FALSE(ParseArcArchive(R"({"sidebar": {}})"));
  const auto odd = ParseArcArchive(
      R"({"items": [1, {}, {"archivedAt": "x"}, {"archivedAt": -5}]})");
  ASSERT_TRUE(odd);
  EXPECT_TRUE(odd->empty());
}

}  // namespace
}  // namespace bro::importer
