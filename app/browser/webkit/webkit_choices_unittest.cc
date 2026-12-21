#include "bro/browser/webkit/webkit_choices.h"

#include "bro/browser/spaces/spaces_prefs.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::webkit {
namespace {

GURL Netflix() {
  return GURL("https://www.netflix.com/browse");
}
GURL Other() {
  return GURL("https://www.example.org/film");
}

TEST(WebKitChoicesTest, TheListWithoutChoices) {
  const base::DictValue none;
  EXPECT_TRUE(OpensWithWebKit(true, none, Netflix()));
  EXPECT_FALSE(OpensWithWebKit(false, none, Netflix()));
  EXPECT_FALSE(OpensWithWebKit(true, none, Other()));
}

TEST(WebKitChoicesTest, ChoicesGoFirstBothWays) {
  const auto choices =
      base::DictValue().Set("netflix.com", false).Set("example.org", true);
  for (const bool list_on : {true, false}) {
    EXPECT_FALSE(OpensWithWebKit(list_on, choices, Netflix()));
    EXPECT_TRUE(OpensWithWebKit(list_on, choices, Other()));
    EXPECT_TRUE(
        OpensWithWebKit(list_on, choices, GURL("https://a.example.org./")));
    EXPECT_FALSE(
        OpensWithWebKit(list_on, choices, GURL("https://notexample.org/")));
    EXPECT_FALSE(OpensWithWebKit(list_on, choices,
                                 GURL("https://example.org.evil.net/")));
    EXPECT_FALSE(OpensWithWebKit(list_on, choices, GURL("ftp://example.org")));
  }
}

TEST(WebKitChoicesTest, TheShopIsNotTheMusic) {
  const GURL video("https://www.amazon.fr/gp/video/home");
  const GURL music("https://music.amazon.fr/");
  base::DictValue choices;
  Choose(true, choices, video, false);
  EXPECT_FALSE(OpensWithWebKit(true, choices, video));
  EXPECT_TRUE(OpensWithWebKit(true, choices, music));
}

TEST(WebKitChoicesTest, OnlyExceptionsAreKept) {
  base::DictValue choices;
  Choose(true, choices, Netflix(), true);
  EXPECT_TRUE(choices.empty());
  Choose(true, choices, Netflix(), false);
  EXPECT_EQ(choices.FindBool("netflix.com"), false);
  Choose(true, choices, Netflix(), true);
  EXPECT_TRUE(choices.empty());

  Choose(true, choices, Other(), true);
  EXPECT_EQ(choices.FindBool("example.org"), true);
  // From one of its subdomains: the same choice.
  Choose(true, choices, GURL("https://a.example.org/"), false);
  EXPECT_TRUE(choices.empty());

  // The list is off: the site chosen still opens with it.
  Choose(false, choices, Netflix(), true);
  EXPECT_TRUE(OpensWithWebKit(false, choices, Netflix()));

  Choose(true, choices, GURL("about:blank"), true);
  EXPECT_EQ(choices.size(), 1u);
}

TEST(WebKitChoicesTest, DeezerWithItsWww) {
  // In the list as "www.deezer.com", among the choices without "www.".
  const GURL deezer("https://www.deezer.com/fr/");
  base::DictValue choices;
  Choose(true, choices, deezer, false);
  EXPECT_FALSE(OpensWithWebKit(true, choices, deezer));
  Choose(true, choices, deezer, true);
  EXPECT_TRUE(OpensWithWebKit(true, choices, deezer));
  EXPECT_TRUE(choices.empty());
}

TEST(WebKitChoicesTest, InTheProfile) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  spaces::RegisterProfilePrefs(prefs.registry());
  EXPECT_TRUE(OpensWithWebKit(&prefs, Netflix()));
  SetOpensWithWebKit(&prefs, Netflix(), false);
  SetOpensWithWebKit(&prefs, Other(), true);
  EXPECT_FALSE(OpensWithWebKit(&prefs, Netflix()));
  EXPECT_TRUE(IsChosen(&prefs, Netflix()));
  EXPECT_FALSE(IsChosen(&prefs, GURL("https://www.disneyplus.com/")));
  EXPECT_EQ(ChosenSites(&prefs),
            (std::vector<std::pair<std::string, bool>>{
                {"example.org", true}, {"netflix.com", false}}));
  ForgetChoice(&prefs, "netflix.com");
  EXPECT_TRUE(OpensWithWebKit(&prefs, Netflix()));

  EXPECT_FALSE(IsOfferDeclined(&prefs, Other()));
  DeclineOffer(&prefs, Other());
  DeclineOffer(&prefs, Other());
  EXPECT_TRUE(IsOfferDeclined(&prefs, Other()));
  EXPECT_EQ(prefs.GetList(spaces::kWebKitDeclinedPref).size(), 1u);
  EXPECT_FALSE(IsOfferDeclined(&prefs, Netflix()));
}

}  // namespace
}  // namespace bro::webkit
