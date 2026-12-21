#include "bro/browser/spaces/spaces_prefs.h"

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

}  // namespace
}  // namespace bro::spaces
