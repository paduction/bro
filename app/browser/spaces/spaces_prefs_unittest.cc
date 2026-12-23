#include "bro/browser/spaces/spaces_prefs.h"

#include "bro/browser/spaces/favorites.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

TEST(SpacesPrefsTest, FormerHuesMoveOnceToTheNearestDot) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  std::vector<Space> spaces(4);
  spaces[0] = {.id = "perso", .name = "Perso", .hue = 295};
  spaces[1] = {.id = "work", .name = "Travail", .hue = 250};
  spaces[2] = {.id = "red", .name = "Rouge", .hue = 350};
  spaces[3] = {.id = "grey", .name = "Gris", .hue = kNeutralGraphite};
  SaveSpaces(&prefs, spaces);

  spaces = LoadSpaces(&prefs);
  ASSERT_EQ(spaces.size(), 4u);
  EXPECT_EQ(spaces[0].hue, 295);
  EXPECT_EQ(spaces[1].hue, 259);
  // 350 is 19° from 331, 17° from 7.
  EXPECT_EQ(spaces[2].hue, 7);
  EXPECT_EQ(spaces[3].hue, kNeutralGraphite);
  EXPECT_TRUE(prefs.GetBoolean(kSpaceHuesSpacedPref));

  // Later, a free hue of the wheel stays.
  spaces[1].hue = 240;
  SaveSpaces(&prefs, spaces);
  EXPECT_EQ(LoadSpaces(&prefs)[1].hue, 240);
}

TEST(SpacesPrefsTest, ThemeIsKeptAsANumber) {
  // A Space from before: its color, then a neighbor, at its intensity.
  EXPECT_EQ(SpaceTint::For(259, kTintNormal, 0),
            (SpaceTint{259, 10, CompanionHue(259), 10}));
  for (int intensity : {kTintSoft, kTintNormal, kTintVivid}) {
    EXPECT_EQ(SpaceTint::For(259, intensity, 0).intensity(), intensity);
  }

  const SpaceTint tint = {340, 31, 20, 0};
  EXPECT_EQ(SpaceTint::For(340, tint.intensity(), tint.theme()), tint);
  EXPECT_GT(tint.theme(), 0);
  // Another color (chosen on the iPhone) takes the gradient along.
  EXPECT_EQ(SpaceTint::For(100, tint.intensity(), tint.theme()),
            (SpaceTint{100, 31, 140, 0}));
  for (const TintPreset& preset : TintPresets()) {
    EXPECT_EQ(SpaceTint::For(preset.tint.hue, 0, preset.tint.theme()),
              preset.tint);
  }
  // Anything else can be drawn.
  for (int value : {-1, 0x1FF, 1 << 30, 12345678}) {
    const SpaceTint any = SpaceTint::For(340, 7, value);
    EXPECT_GE(any.end_hue, 0);
    EXPECT_LT(any.end_hue, 360);
    EXPECT_LE(any.strength, SpaceTint::kMaxStrength);
    EXPECT_LE(any.end_strength, SpaceTint::kMaxStrength);
  }

  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  std::vector<Space> spaces(1);
  spaces[0] = {.id = "perso", .name = "Perso", .hue = 295,
               .theme = tint.theme()};
  SaveSpaces(&prefs, spaces);
  EXPECT_EQ(LoadSpaces(&prefs)[0].theme, tint.theme());
}

TEST(SpacesPrefsTest, SeparateSpacesShareSignIns) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  std::vector<Space> spaces(3);
  spaces[0] = {.id = "perso", .name = "Perso", .hue = 295};
  spaces[1] = {.id = "work", .name = "Travail", .hue = 259,
               .partition = "work"};
  // Sharing Travail's.
  spaces[2] = {.id = "client", .name = "Client", .hue = 151,
               .partition = "work"};
  SaveSpaces(&prefs, spaces);

  spaces = LoadSpaces(&prefs);
  ASSERT_EQ(spaces.size(), 3u);
  for (const Space& space : spaces) {
    EXPECT_TRUE(space.partition.empty()) << space.name;
  }
  EXPECT_TRUE(prefs.GetBoolean(kSignInsSharedPref));
  const base::ListValue& to_merge = prefs.GetList(kPartitionsToMergePref);
  ASSERT_EQ(to_merge.size(), 1u);
  EXPECT_EQ(to_merge[0].GetString(), "work");

  // Separated again later (an import, another device's sync): it shares
  // them again, its cookies merged too.
  spaces[1].partition = "work2";
  SaveSpaces(&prefs, spaces);
  EXPECT_TRUE(LoadSpaces(&prefs)[1].partition.empty());
  EXPECT_EQ(prefs.GetList(kPartitionsToMergePref).size(), 2u);
}

TEST(SpacesPrefsTest, NewSpacesShareSignIns) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  const std::vector<Space> spaces = LoadSpaces(&prefs);
  ASSERT_EQ(spaces.size(), 2u);
  EXPECT_TRUE(spaces[1].partition.empty());
  EXPECT_TRUE(MakeNewSpace(spaces).partition.empty());
}

TEST(SpacesPrefsTest, ProfileOfSpace) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  std::vector<Space> spaces(3);
  spaces[0] = {.id = "perso", .name = "Perso", .hue = 295};
  spaces[1] = {.id = "work", .name = "Travail", .hue = 259};
  spaces[2] = {.id = "client", .name = "Client", .hue = 151};
  SaveSpaces(&prefs, spaces);
  // Nothing written for the common one: an older Bro's Spaces stay as they
  // were.
  for (const base::Value& space : prefs.GetList(kSpacesPref)) {
    EXPECT_FALSE(space.GetDict().contains("profile"));
  }
  EXPECT_TRUE(LoadSpaceProfiles(&prefs).empty());

  spaces[1].profile = "p1";
  spaces[2].profile = "p1";
  SaveSpaces(&prefs, spaces);
  spaces = LoadSpaces(&prefs);
  EXPECT_EQ(spaces[0].profile, "");
  EXPECT_EQ(spaces[1].profile, "p1");
  EXPECT_EQ(spaces[2].profile, "p1");

  // Back to the common one: written, for the other Macs to follow.
  spaces[1].profile.clear();
  SaveSpaces(&prefs, spaces);
  const std::string* written =
      prefs.GetList(kSpacesPref)[1].GetDict().FindString("profile");
  ASSERT_TRUE(written);
  EXPECT_EQ(*written, "");
}

TEST(SpacesPrefsTest, SpaceProfiles) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  SaveSpaceProfiles(&prefs, {{"p1", "Pro"}});
  // One chosen on another Mac: known by its Space only, named after it.
  std::vector<Space> spaces(2);
  spaces[0] = {.id = "work", .name = "Travail", .hue = 259, .profile = "p1"};
  spaces[1] = {.id = "client", .name = "Client", .hue = 151, .profile = "p2"};
  SaveSpaces(&prefs, spaces);
  const std::vector<SpaceProfile> all = LoadSpaceProfiles(&prefs);
  ASSERT_EQ(all.size(), 2u);
  EXPECT_EQ(all[0].name, "Pro");
  EXPECT_EQ(all[1].id, "p2");
  EXPECT_EQ(all[1].name, "Client");
}

// The id names a folder, and may come from another Mac.
TEST(SpacesPrefsTest, OnlyPlainProfileIds) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  for (const char* id : {"../../Default", "a/b", "é", "..", "a b"}) {
    std::vector<Space> spaces(1);
    spaces[0] = {.id = "work", .name = "Travail", .hue = 259, .profile = id};
    SaveSpaces(&prefs, spaces);
    SaveSpaceProfiles(&prefs, {{id, "Pro"}});
    EXPECT_EQ(LoadSpaces(&prefs)[0].profile, "") << id;
    EXPECT_TRUE(LoadSpaceProfiles(&prefs).empty()) << id;
  }
}

TEST(SpacesPrefsTest, ProfileOfTab) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterProfilePrefs(prefs.registry());
  std::vector<Space> spaces(2);
  spaces[0] = {.id = "perso", .name = "Perso", .hue = 295};
  spaces[1] = {.id = "work", .name = "Travail", .hue = 259, .profile = "p1"};
  SaveSpaces(&prefs, spaces);
  std::vector<Favorite> favorites = {
      MakeFavorite("A", "https://a.example/"),
      MakeFavorite("B", "https://b.example/"),
      MakeFavorite("C", "https://c.example/")};
  favorites[1].space_id = SharedFavoritesOf("p1");
  favorites[2].space_id = "work";
  SaveFavorites(&prefs, favorites);

  EXPECT_EQ(ProfileOfTab(&prefs, "perso", ""), "");
  EXPECT_EQ(ProfileOfTab(&prefs, "work", ""), "p1");
  EXPECT_EQ(ProfileOfTab(&prefs, "gone", ""), "");
  // A favorite's tab: its list's profile, whatever Space it was opened from.
  EXPECT_EQ(ProfileOfTab(&prefs, "work", favorites[0].id), "");
  EXPECT_EQ(ProfileOfTab(&prefs, "perso", favorites[1].id), "p1");
  EXPECT_EQ(ProfileOfTab(&prefs, "perso", favorites[2].id), "p1");
}

}  // namespace
}  // namespace bro::spaces
