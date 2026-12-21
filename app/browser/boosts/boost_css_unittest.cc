#include "bro/browser/boosts/boost_css.h"

#include <string>

#include "bro/browser/boosts/boost_rules.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::boosts {

namespace {

bool Has(const std::string& css, std::string_view part) {
  return css.find(part) != std::string::npos;
}

}  // namespace

TEST(BoostCssTest, NothingToChange) {
  Boost boost;
  EXPECT_EQ("", MakeCss(boost, true));
  // Not CSS's to do.
  boost.dark = true;
  boost.text_size = 120;
  EXPECT_EQ("", MakeCss(boost, true));
}

TEST(BoostCssTest, TurnedOff) {
  Boost boost;
  boost.hue = 200;
  boost.css = "a{}";
  boost.enabled = false;
  EXPECT_EQ("", MakeCss(boost, true));
}

TEST(BoostCssTest, Colors) {
  Boost boost;
  boost.brightness = 85;
  std::string css = MakeCss(boost, true);
  EXPECT_TRUE(Has(css, "backdrop-filter:brightness(0.85)!important"));
  EXPECT_FALSE(Has(css, "html::after"));
  EXPECT_TRUE(Has(css, "pointer-events:none!important"));
  boost.hue = 259;
  boost.tint = 50;
  css = MakeCss(boost, true);
  EXPECT_TRUE(Has(css, "brightness(0.85) saturate(0.70)"));
  EXPECT_TRUE(Has(css, "oklch(0.890 0.085 259)"));
  EXPECT_TRUE(Has(css, "multiply"));
  boost.dark = true;
  EXPECT_TRUE(Has(MakeCss(boost, true), "screen!important"));
  // A frame lies under the page's colors.
  EXPECT_EQ("", MakeCss(boost, false));
}

TEST(BoostCssTest, FontAndHidden) {
  Boost boost;
  boost.font = Font::kMono;
  ASSERT_TRUE(AddHidden(boost, "#promo", ""));
  // Not added by AddHidden().
  boost.hidden.push_back({"a{}body", ""});
  for (bool main_frame : {true, false}) {
    const std::string css = MakeCss(boost, main_frame);
    EXPECT_TRUE(Has(css, "Menlo"));
    EXPECT_TRUE(Has(css, "#promo{display:none!important}"));
    EXPECT_FALSE(Has(css, "a{}body"));
  }
}

TEST(BoostCssTest, OwnCssIsLast) {
  Boost boost;
  boost.contrast = 110;
  boost.css = "p{color:red";
  EXPECT_TRUE(MakeCss(boost, true).ends_with("p{color:red"));
}

TEST(BoostCssTest, HarmlessCssStays) {
  for (const char* css :
       {"a{color:red}", "@media (min-width:1px){p{margin:0 auto}}",
        ".sm\\:flex{display:flex}", "a::after{content:\"url(x)\"}",
        "/* url(x) */ b{}", "@KEYFRAMES a{from{opacity:0}}",
        "a{background:linear-gradient(red,blue)}", "a{color:var(--url)}",
        "a{b:\"unclosed\nc:d}", "é{}", "\\", "\"\\", "@", "/*"}) {
    EXPECT_EQ(css, CleanCss(css));
    EXPECT_FALSE(HasBlockedCss(css)) << css;
  }
}

TEST(BoostCssTest, NothingLoads) {
  EXPECT_EQ("a{background:bro-blocked(http://x)}",
            CleanCss("a{background:url(http://x)}"));
  EXPECT_EQ("@bro-blocked \"http://x\";", CleanCss("@import \"http://x\";"));
  for (const char* css :
       {"a{b:URL(x)}", "a{b:u\\72l(x)}", "a{b:\\75 rl(x)}",
        "a{b:\\000075rl(x)}", "a{b:\\u\\r\\l(x)}", "a{b:image-set(\"x\" 1x)}",
        "a{b:-webkit-image-set(\"x\" 1x)}", "a{b:src(\"x\")}",
        "a{--c:url(x)}", "a{b:1url(x)}", "@font-face{src:local(x)}",
        "@\\69mport \"x\";", "@namespace \"x\";", "@charset \"x\";",
        // A string the line's end closes, and one it does not.
        "a{b:\"\nurl(x)\"}", "a{b:\"\\\r\n\"url(x)\"\"}",
        "a{b:\"\\\"\"url(x)}", "/**/a{b:url(x)}", "/*\"*/a{b:url(x)}"}) {
    EXPECT_TRUE(HasBlockedCss(css)) << css;
    EXPECT_FALSE(HasBlockedCss(CleanCss(css))) << css;
  }
  // Two halves of a name do not join.
  EXPECT_FALSE(Has(CleanCss(std::string("ur\0l(x)", 7)), "url("));
}

}  // namespace bro::boosts
