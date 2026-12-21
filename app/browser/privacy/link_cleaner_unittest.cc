#include "bro/browser/privacy/link_cleaner.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::privacy {
namespace {

std::string Clean(const char* url) {
  return CleanUrl(GURL(url)).spec();
}

TEST(LinkCleanerTest, TakesOutTrackingParameters) {
  EXPECT_EQ(Clean("https://example.com/a?utm_source=mail&utm_medium=x"),
            "https://example.com/a");
  EXPECT_EQ(Clean("https://example.com/a?id=3&fbclid=abc&page=2#top"),
            "https://example.com/a?id=3&page=2#top");
  EXPECT_EQ(Clean("https://shop.fr/p?GCLID=1&pk_campaign=x&q=chaise"),
            "https://shop.fr/p?q=chaise");
  EXPECT_EQ(Clean("https://news.fr/?mc_eid=1&_hsenc=2&mtm_source=3"),
            "https://news.fr/");
}

TEST(LinkCleanerTest, KeepsTheRest) {
  EXPECT_EQ(Clean("https://example.com/?ref=home&utmost=1&q=utm_source"),
            "https://example.com/?ref=home&utmost=1&q=utm_source");
  EXPECT_EQ(Clean("https://example.com/search?q=a&&b"),
            "https://example.com/search?q=a&&b");
  EXPECT_EQ(Clean("ftp://example.com/?utm_source=x"),
            "ftp://example.com/?utm_source=x");
}

TEST(LinkCleanerTest, ShareIdentifierOnlyWhereItIsOne) {
  EXPECT_EQ(Clean("https://youtu.be/abc?si=XYZ"), "https://youtu.be/abc");
  EXPECT_EQ(Clean("https://www.youtube.com/watch?v=abc&si=XYZ"),
            "https://www.youtube.com/watch?v=abc");
  EXPECT_EQ(Clean("https://example.com/?si=1"), "https://example.com/?si=1");
}

}  // namespace
}  // namespace bro::privacy
