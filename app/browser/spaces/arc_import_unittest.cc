#include "bro/browser/spaces/arc_import.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

// Arc's sidebar, cut down: two Spaces (one themed blue, one without a
// theme, of another Arc profile), pinned tabs and a folder, a split, and
// favorites: two for the default profile, one for the other.
constexpr char kSidebar[] = R"({
  "sidebar": {"containers": [{"global": {}}, {
    "topAppsContainerIDs": [{"default": true}, "TOP",
        {"custom": {"_0": {"directoryBasename": "Profile 1"}}}, "TOP2"],
    "spaces": ["S1", {
        "id": "S1", "title": "Travail",
        "containerIDs": ["unpinned", "U1", "pinned", "P1"],
        "customInfo": {"windowTheme": {"primaryColorPalette": {"midTone":
            {"red": 0.2, "green": 0.4, "blue": 0.9, "alpha": 1}}}}
      }, "S2", {
        "id": "S2", "title": "",
        "containerIDs": ["unpinned", "U2", "pinned", "P2"],
        "profile": {"custom": {"_0": {"directoryBasename": "Profile 1"}}}
      }],
    "items": [
      "P1", {"id": "P1", "childrenIds": ["T1", "F1", "SP"],
             "data": {"itemContainer": {}}},
      "T1", {"id": "T1", "title": null, "childrenIds": [],
             "data": {"tab": {"savedURL": "https://linear.app/",
                              "savedTitle": "Linear"}}},
      "F1", {"id": "F1", "title": "Docs", "childrenIds": ["T2"],
             "data": {"list": {}}},
      "T2", {"id": "T2", "title": "Le wiki", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://wiki.example/",
                              "savedTitle": "Wiki"}}},
      "SP", {"id": "SP", "childrenIds": ["T3", "T4"],
             "data": {"splitView": {}}},
      "T3", {"id": "T3", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://a.example/",
                              "savedTitle": "A"}}},
      "T4", {"id": "T4", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://b.example/",
                              "savedTitle": "B"}}},
      "U1", {"id": "U1", "childrenIds": ["T5"], "data": {"itemContainer": {}}},
      "T5", {"id": "T5", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://today.example/",
                              "savedTitle": "Today"}}},
      "P2", {"id": "P2", "childrenIds": [], "data": {"itemContainer": {}}},
      "TOP", {"id": "TOP", "childrenIds": ["G1", "G2"],
              "data": {"itemContainer": {}}},
      "G1", {"id": "G1", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://mail.google.com/",
                              "savedTitle": "(12) Gmail"}}},
      "G2", {"id": "G2", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://youtube.com/",
                              "savedTitle": "YouTube"}}},
      "TOP2", {"id": "TOP2", "childrenIds": ["G3"],
               "data": {"itemContainer": {}}},
      "G3", {"id": "G3", "childrenIds": [],
             "data": {"tab": {"savedURL": "https://figma.com/",
                              "savedTitle": "Figma"}}}
    ]}]}
})";

TEST(ArcImportTest, SpacesPinnedAndFavorites) {
  std::optional<ArcImport> arc = ParseArcSidebar(kSidebar);
  ASSERT_TRUE(arc);
  ASSERT_EQ(arc->spaces.size(), 2u);

  const Space& work = arc->spaces[0];
  EXPECT_EQ(work.name, "Travail");
  // Blue: the wheel's 259.
  EXPECT_EQ(work.hue, 259);
  // Linear, the "Docs" folder, then the split's two pages; not today's tab.
  ASSERT_EQ(work.pinned.size(), 4u);
  EXPECT_EQ(work.pinned[0].url, "https://linear.app/");
  EXPECT_EQ(work.pinned[0].title, "Linear");
  EXPECT_FALSE(work.pinned[0].renamed);
  ASSERT_TRUE(work.pinned[1].is_folder());
  EXPECT_EQ(work.pinned[1].title, "Docs");
  ASSERT_EQ(work.pinned[1].children.size(), 1u);
  EXPECT_EQ(work.pinned[1].children[0].title, "Le wiki");
  EXPECT_TRUE(work.pinned[1].children[0].renamed);
  EXPECT_EQ(work.pinned[2].url, "https://a.example/");
  EXPECT_EQ(work.pinned[3].url, "https://b.example/");

  // No title: a name; no theme: the palette's first hue.
  EXPECT_EQ(arc->spaces[1].name, "Arc 2");
  EXPECT_TRUE(arc->spaces[1].pinned.empty());
  EXPECT_NE(work.id, arc->spaces[1].id);

  ASSERT_EQ(arc->favorites.size(), 2u);
  EXPECT_EQ(arc->favorites[0].url, "https://mail.google.com/");
  // Without the unread count the page had when Arc saved it.
  EXPECT_EQ(arc->favorites[0].title, "Gmail");
  EXPECT_EQ(arc->favorites[1].title, "YouTube");

  EXPECT_EQ((std::vector<std::string>{"Default", "Profile 1"}),
            arc->profile_folders);

  // Each Space's own: its profile's grid (the default one: no "profile"),
  // with ids of their own.
  ASSERT_EQ(arc->space_favorites.size(), 2u);
  ASSERT_EQ(arc->space_favorites[0].size(), 2u);
  EXPECT_EQ(arc->space_favorites[0][0].url, "https://mail.google.com/");
  EXPECT_NE(arc->space_favorites[0][0].id, arc->favorites[0].id);
  ASSERT_EQ(arc->space_favorites[1].size(), 1u);
  EXPECT_EQ(arc->space_favorites[1][0].title, "Figma");
}

TEST(ArcImportTest, NotArc) {
  EXPECT_FALSE(ParseArcSidebar("{}"));
  EXPECT_FALSE(ParseArcSidebar("not json"));
  EXPECT_FALSE(ParseArcSidebar(R"({"sidebar": {"containers": []}})"));
}

TEST(ArcImportTest, OklchHue) {
  // The hue of Bro's own accent colors comes back.
  EXPECT_NEAR(OklchHue(0, 0, 1), 264, 1);   // Blue.
  EXPECT_NEAR(OklchHue(1, 0, 0), 29, 1);    // Red.
  EXPECT_NEAR(OklchHue(0, 1, 0), 142, 1);   // Green.
}

}  // namespace
}  // namespace bro::spaces
