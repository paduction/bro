#include "bro/browser/spaces/favorites.h"

#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

TEST(FavoritesTest, KeepsTheirSpace) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterFavoritesPrefs(prefs.registry());
  EXPECT_FALSE(prefs.GetBoolean(kFavoritesPerSpacePref));
  Favorite shared = MakeFavorite("Gmail", "https://mail.google.com/");
  shared.size = TileSize::kBig;
  Favorite own = MakeFavorite("Gmail", "https://mail.google.com/");
  own.space_id = "work";
  SaveFavorites(&prefs, {shared, own});
  const std::vector<Favorite> favorites = LoadFavorites(&prefs);
  ASSERT_EQ(favorites.size(), 2u);
  EXPECT_EQ(favorites[0].id, shared.id);
  EXPECT_TRUE(favorites[0].space_id.empty());
  EXPECT_EQ(favorites[0].size, TileSize::kBig);
  EXPECT_EQ(favorites[1].id, own.id);
  EXPECT_NE(favorites[1].id, favorites[0].id);
  EXPECT_EQ(favorites[1].space_id, "work");
  EXPECT_EQ(favorites[1].size, TileSize::kNormal);
}

TEST(FavoritesTest, DuplicatesInOnePlaceGo) {
  Favorite youtube = MakeFavorite("YouTube", "https://www.youtube.com/");
  Favorite again = MakeFavorite("YouTube", "https://WWW.youtube.com");
  Favorite threads = MakeFavorite("Threads", "https://www.threads.com/");
  Favorite other_site = MakeFavorite("Threads", "https://www.threads.net/");
  Favorite in_work = MakeFavorite("YouTube", "https://www.youtube.com/");
  in_work.space_id = "work";
  std::vector<Favorite> favorites = {youtube, threads, again, other_site,
                                     in_work};
  const std::map<std::string, std::string> removed =
      RemoveDuplicateFavorites(favorites);
  ASSERT_EQ(favorites.size(), 4u);
  EXPECT_EQ(favorites[0].id, youtube.id);
  EXPECT_EQ(favorites[1].id, threads.id);
  EXPECT_EQ(favorites[2].id, other_site.id);
  EXPECT_EQ(favorites[3].id, in_work.id);
  ASSERT_EQ(removed.size(), 1u);
  EXPECT_EQ(removed.at(again.id), youtube.id);
}

}  // namespace
}  // namespace bro::spaces
