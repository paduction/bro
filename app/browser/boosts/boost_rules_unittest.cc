#include "bro/browser/boosts/boost_rules.h"

#include <string>

#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/values_test_util.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::boosts {

TEST(BoostRulesTest, Sites) {
  EXPECT_EQ("example.com", SiteOf(GURL("https://example.com/a?b")));
  EXPECT_EQ("example.com", SiteOf(GURL("https://www.example.com/")));
  EXPECT_EQ("example.com", SiteOf(GURL("http://WWW.Example.com.:8080/")));
  EXPECT_EQ("mail.example.com", SiteOf(GURL("https://mail.example.com/")));
  EXPECT_EQ("www.com", SiteOf(GURL("https://www.com/")));
  EXPECT_EQ("localhost", SiteOf(GURL("http://localhost:3000/")));
}

TEST(BoostRulesTest, RefusedSites) {
  EXPECT_EQ("", SiteOf(GURL("chrome://settings")));
  EXPECT_EQ("", SiteOf(GURL("chrome-extension://abcdefgh/page.html")));
  EXPECT_EQ("", SiteOf(GURL("file:///Users/me/page.html")));
  EXPECT_EQ("", SiteOf(GURL("about:blank")));
  EXPECT_EQ("", SiteOf(GURL()));
  EXPECT_EQ("", SiteOf(GURL("https://chromewebstore.google.com/detail/x")));
  EXPECT_EQ("", SiteOf(GURL("https://chrome.google.com/webstore/detail/x")));
  EXPECT_EQ("chrome.google.com", SiteOf(GURL("https://chrome.google.com/")));
}

TEST(BoostRulesTest, KeptAndReadBack) {
  Boost boost;
  boost.enabled = false;
  boost.hue = 0;
  boost.tint = 70;
  boost.brightness = 90;
  boost.contrast = 120;
  boost.dark = true;
  boost.font = Font::kRounded;
  boost.text_size = 115;
  boost.css = "a{color:red}";
  ASSERT_TRUE(AddHidden(boost, "#promo", "Promo"));
  const auto pref = WithBoost(base::DictValue(), "example.com", boost);
  ASSERT_TRUE(pref);
  EXPECT_EQ(1, pref->FindInt("version"));
  EXPECT_EQ(boost, FindBoost(*pref, "example.com"));
  EXPECT_FALSE(FindBoost(*pref, "www.example.com"));
  EXPECT_FALSE(FindBoost(*pref, "com"));
  EXPECT_FALSE(FindBoost(*pref, ""));
}

TEST(BoostRulesTest, EmptyIsRemoved) {
  Boost boost;
  EXPECT_TRUE(boost.IsEmpty());
  boost.dark = true;
  auto pref = WithBoost(base::DictValue(), "a.com", boost);
  pref = WithBoost(*pref, "b.com", boost);
  // Turned off is not empty; a color without any of it is.
  Boost tint;
  tint.hue = 200;
  tint.tint = 0;
  EXPECT_TRUE(tint.IsEmpty());
  pref = WithBoost(*pref, "a.com", tint);
  ASSERT_EQ(1u, AllBoosts(*pref).size());
  EXPECT_EQ("b.com", AllBoosts(*pref)[0].first);
}

TEST(BoostRulesTest, DamagedEntries) {
  const base::DictValue pref = base::test::ParseJsonDict(R"({
    "version": 1,
    "sites": {
      "list.com": [],
      "text.com": "dark",
      "odd.com": {
        "enabled": "no", "hue": 720, "tint": 900, "brightness": -3,
        "contrast": "high", "dark": 1, "font": "comic", "text_size": 10,
        "hidden": [3, {}, {"selector": 4}, {"selector": "a{}"},
                   {"selector": "#ok"}, {"selector": "#ok", "label": "twice"}],
        "css": {}
      }
    }
  })");
  ASSERT_EQ(1u, AllBoosts(pref).size());
  const std::optional<Boost> boost = FindBoost(pref, "odd.com");
  ASSERT_TRUE(boost);
  EXPECT_TRUE(boost->enabled);
  EXPECT_EQ(kNoHue, boost->hue);
  EXPECT_EQ(100, boost->tint);
  EXPECT_EQ(kMinBrightness, boost->brightness);
  EXPECT_EQ(100, boost->contrast);
  EXPECT_FALSE(boost->dark);
  EXPECT_EQ(Font::kSite, boost->font);
  EXPECT_EQ(kMinTextSize, boost->text_size);
  ASSERT_EQ(1u, boost->hidden.size());
  EXPECT_EQ("#ok", boost->hidden[0].selector);
  EXPECT_EQ("", boost->css);
  EXPECT_FALSE(FindBoost(pref, "list.com"));

  EXPECT_TRUE(AllBoosts(base::test::ParseJsonDict(R"({"sites": 3})")).empty());
  // Written over what cannot be read, and the others kept as they are.
  Boost dark;
  dark.dark = true;
  EXPECT_TRUE(
      WithBoost(base::test::ParseJsonDict(R"({"sites": 3})"), "a.com", dark));
  const auto more = WithBoost(pref, "a.com", dark);
  ASSERT_TRUE(more);
  EXPECT_EQ("comic", *more->FindDict("sites")->FindDict("odd.com")->FindString(
                         "font"));
}

TEST(BoostRulesTest, NewerVersionKept) {
  Boost dark;
  dark.dark = true;
  const auto pref =
      WithBoost(base::test::ParseJsonDict(R"({"version": 4})"), "a.com", dark);
  EXPECT_EQ(4, pref->FindInt("version"));
}

TEST(BoostRulesTest, Limits) {
  Boost boost;
  for (size_t i = 0; i < kMaxHidden; ++i) {
    EXPECT_TRUE(AddHidden(boost, "#a" + base::NumberToString(i), ""));
  }
  EXPECT_FALSE(AddHidden(boost, "#more", ""));

  // Cut between two letters, not in one.
  boost.css = std::string(kMaxCssLength - 1, 'a') + "é";
  base::DictValue pref = *WithBoost(base::DictValue(), "a.com", boost);
  EXPECT_EQ(kMaxCssLength - 1, FindBoost(pref, "a.com")->css.size());

  Boost dark;
  dark.dark = true;
  for (size_t i = 1; i < kMaxSites; ++i) {
    pref = *WithBoost(pref, base::NumberToString(i) + ".com", dark);
  }
  EXPECT_FALSE(WithBoost(pref, "new.com", dark));
  EXPECT_TRUE(WithBoost(pref, "a.com", dark));
}

TEST(BoostRulesTest, Selectors) {
  EXPECT_TRUE(IsSafeSelector("#masthead"));
  EXPECT_TRUE(IsSafeSelector("main > section:nth-of-type(3) > div"));
  EXPECT_TRUE(IsSafeSelector("a[href=\"/premium\"]"));
  EXPECT_TRUE(IsSafeSelector("aside[aria-label=\"À lire, aussi\"]"));
  EXPECT_TRUE(IsSafeSelector("a[title=\"Tout > *\"]"));
  EXPECT_TRUE(IsSafeSelector("[id^=\"div-gpt-ad\"]"));
  for (const char* bad :
       {"", " ", " #a", "*", "html", "BODY", ":root", "#a > *", "#a, body",
        "#a{}", "#a}html{", "#a;", "@import", "#a/*", "#a\\", "a[b=\"c]",
        "a[b='c']", "a[b", "a:not(b", "a)b(", "a\nb", "a<b", "a >"}) {
    EXPECT_FALSE(IsSafeSelector(bad)) << bad;
  }
  EXPECT_FALSE(IsSafeSelector(std::string(kMaxSelectorLength + 1, 'a')));
  EXPECT_FALSE(IsSafeSelector("#\xFF"));
}

TEST(BoostRulesTest, Labels) {
  EXPECT_EQ("Abonnez-vous dès maintenant",
            CleanLabel("  Abonnez-vous\n\tdès  maintenant "));
  EXPECT_EQ("a b", CleanLabel("a\u202E b"));
  EXPECT_EQ("", CleanLabel("\xFF"));
  const std::string cut = CleanLabel(std::string(200, 'x'));
  EXPECT_EQ(std::string(kMaxLabelLength - 1, 'x') + "…", cut);
}

}  // namespace bro::boosts
