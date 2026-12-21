#include "bro/browser/spaces/layouts.h"

#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

TEST(LayoutsTest, SavesAndLoads) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterLayoutsPrefs(prefs.registry());
  LayoutWindow window{.display_id = 4280124161,
                      .screen = 1,
                      .place = gfx::RectF(0.5, 0, 0.5, 1),
                      .fullscreen = true,
                      .space_id = "work",
                      .pages = {"https://slack.com/", "https://linear.app/"},
                      .stacked = true};
  AddLayout(&prefs, {"a", "Travail", {window}});
  const std::vector<Layout> layouts = LoadLayouts(&prefs);
  ASSERT_EQ(layouts.size(), 1u);
  EXPECT_EQ(layouts[0].name, "Travail");
  ASSERT_EQ(layouts[0].windows.size(), 1u);
  const LayoutWindow& loaded = layouts[0].windows[0];
  EXPECT_EQ(loaded.display_id, 4280124161);
  EXPECT_EQ(loaded.screen, 1);
  EXPECT_EQ(loaded.place, gfx::RectF(0.5, 0, 0.5, 1));
  EXPECT_TRUE(loaded.fullscreen);
  EXPECT_EQ(loaded.space_id, "work");
  EXPECT_EQ(loaded.pages, window.pages);
  EXPECT_TRUE(loaded.stacked);
}

TEST(LayoutsTest, SameNameReplacesInPlace) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterLayoutsPrefs(prefs.registry());
  AddLayout(&prefs, {"a", "Travail", {LayoutWindow{.space_id = "1"}}});
  AddLayout(&prefs, {"b", "Soir", {LayoutWindow{.space_id = "2"}}});
  AddLayout(&prefs, {"c", "Travail", {LayoutWindow{.space_id = "3"}}});
  std::vector<Layout> layouts = LoadLayouts(&prefs);
  ASSERT_EQ(layouts.size(), 2u);
  EXPECT_EQ(layouts[0].id, "a");
  EXPECT_EQ(layouts[0].windows[0].space_id, "3");
  RemoveLayout(&prefs, "a");
  layouts = LoadLayouts(&prefs);
  ASSERT_EQ(layouts.size(), 1u);
  EXPECT_EQ(layouts[0].name, "Soir");
}

TEST(LayoutsTest, PlaceScalesToAnotherScreen) {
  const gfx::Rect work_area(0, 25, 1440, 875);
  const gfx::RectF place = PlaceIn(gfx::Rect(720, 25, 720, 875), work_area);
  EXPECT_FLOAT_EQ(place.x(), 0.5f);
  EXPECT_FLOAT_EQ(place.width(), 0.5f);
  // The right half of a larger screen to the right.
  EXPECT_EQ(BoundsFor(place, gfx::Rect(1440, 0, 2560, 1415)),
            gfx::Rect(2720, 0, 1280, 1415));
  // Never smaller than kMinWindowSize, always inside.
  EXPECT_EQ(BoundsFor(gfx::RectF(0.9, 0.9, 0.05, 0.05), work_area),
            gfx::Rect(960, 540, 480, 360));
}

TEST(LayoutsTest, MatchesWindowsBySpaceThenScreen) {
  const std::vector<LayoutWindow> saved = {
      {.display_id = 1, .space_id = "work"},
      {.display_id = 2, .space_id = "perso"},
      {.display_id = 2, .space_id = "music"}};
  const std::vector<OpenWindow> open = {{"perso", 1}, {"other", 2}};
  const std::vector<std::optional<size_t>> match = MatchWindows(saved, open);
  ASSERT_EQ(match.size(), 3u);
  // "perso" keeps its window, "music" takes the other one on its screen,
  // "work" gets a new window.
  EXPECT_EQ(match[0], std::nullopt);
  EXPECT_EQ(match[1], 0u);
  EXPECT_EQ(match[2], 1u);
}

}  // namespace
}  // namespace bro::spaces
