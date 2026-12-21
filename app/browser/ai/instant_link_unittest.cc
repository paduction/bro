#include "bro/browser/ai/instant_link.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::ai {
namespace {

TEST(InstantLinkTest, Query) {
  EXPECT_EQ(u"wikipédia lisbonne", InstantLinkQuery(u"ouvre wikipédia lisbonne"));
  EXPECT_EQ(u"la météo", InstantLinkQuery(u" Ouvre-moi  la météo "));
  EXPECT_EQ(u"github chromium", InstantLinkQuery(u"open github chromium"));
  EXPECT_EQ(u"the docs", InstantLinkQuery(u"go to the docs"));
  EXPECT_EQ(u"", InstantLinkQuery(u"open source licences"));
  EXPECT_EQ(u"", InstantLinkQuery(u"ouvre"));
  EXPECT_EQ(u"", InstantLinkQuery(u"ouvre a"));
  EXPECT_EQ(u"", InstantLinkQuery(u"ouverture des magasins"));
  EXPECT_EQ(u"", InstantLinkQuery(u"météo"));
  EXPECT_EQ(u"", InstantLinkQuery(u""));
}

TEST(InstantLinkTest, Url) {
  EXPECT_EQ("https://duckduckgo.com/?q=%5Ca%20%26%20b%3Dc%23",
            InstantLinkUrl(u"a & b=c#").spec());
}

}  // namespace
}  // namespace bro::ai
