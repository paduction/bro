#include "bro/browser/ai/title_cleaner.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::ai {
namespace {

TEST(TitleCleanerTest, SiteName) {
  auto clean = [](std::u16string_view title, const char* url) {
    return RemoveSiteName(title, GURL(url));
  };
  EXPECT_EQ(u"Casque audio Sony",
            clean(u"Amazon.fr : Casque audio Sony", "https://www.amazon.fr/a"));
  EXPECT_EQ(u"Lisbonne",
            clean(u"Lisbonne — Wikipédia", "https://fr.wikipedia.org/wiki/L"));
  EXPECT_EQ(u"La météo",
            clean(u"La météo | Le Monde", "https://www.lemonde.fr/"));
  EXPECT_EQ(u"A - B", clean(u"YouTube - A - B - YouTube",
                            "https://www.youtube.com/watch?v=1"));
  // Nothing else in it, not a name, or no separator.
  EXPECT_EQ(u"YouTube", clean(u"YouTube", "https://www.youtube.com/"));
  EXPECT_EQ(u"GitHub - GitHub", clean(u"GitHub - GitHub", "about:blank"));
  EXPECT_EQ(u"Note: à lire", clean(u"Note: à lire", "https://example.com/"));
  EXPECT_EQ(u"Amazon et les autres",
            clean(u"Amazon et les autres", "https://www.amazon.fr/"));
  EXPECT_EQ(u"", clean(u"", "https://example.com/"));
}

TEST(TitleCleanerTest, Count) {
  EXPECT_EQ(u"(3) ", SplitTitleCount(u"(3) Messages").first);
  EXPECT_EQ(u"Messages", SplitTitleCount(u"(99+) Messages").second);
  EXPECT_EQ(u"(2026) ", SplitTitleCount(u"(2026) Film").first);
  EXPECT_EQ(u"(a) b", SplitTitleCount(u"(a) b").second);
  EXPECT_EQ(u"(3)", SplitTitleCount(u"(3)").second);
  EXPECT_EQ(u"", SplitTitleCount(u"").second);
}

TEST(TitleCleanerTest, WhatTheModelMayAnswer) {
  const std::u16string title =
      u"Casque audio sans fil Sony WH-1000XM6, réduction de bruit";
  EXPECT_EQ(u"Casque Sony WH-1000XM6",
            CheckedShortTitle(u"« Casque Sony WH-1000XM6 »\n", title));
  EXPECT_EQ(u"Casque SONY", CheckedShortTitle(u"casque SONY", title));
  // A word of its own, too long, several lines, empty.
  EXPECT_EQ(u"", CheckedShortTitle(u"Casque Bose", title));
  EXPECT_EQ(u"", CheckedShortTitle(title, title));
  EXPECT_EQ(u"", CheckedShortTitle(u"Casque\nSony", title));
  EXPECT_EQ(u"", CheckedShortTitle(u" — ", title));
  EXPECT_EQ(u"", CheckedShortTitle(u"", title));
}

TEST(TitleCleanerTest, KeepsTheCapital) {
  EXPECT_EQ(u"Chats domestiques",
            CheckedShortTitle(u"chats domestiques",
                              u"Les chats domestiques, leur histoire"));
  EXPECT_EQ(u"chats domestiques",
            CheckedShortTitle(u"chats domestiques",
                              u"les chats domestiques, leur histoire"));
}

TEST(TitleCleanerTest, ItsFirstPart) {
  EXPECT_EQ(u"Les chats domestiques",
            FirstPart(u"Les chats domestiques : histoire, soins | Journal"));
  EXPECT_EQ(u"Les chats domestiques",
            FirstPart(u"Les chats domestiques | Journal : les animaux"));
  EXPECT_EQ(u"", FirstPart(u"Show HN: a small browser for the Mac"));
  EXPECT_EQ(u"", FirstPart(u"Un titre sans rien pour le couper"));
  EXPECT_EQ(u"", FirstPart(u""));
}

TEST(TitleCleanerTest, WorthShortening) {
  EXPECT_TRUE(CanShortenTitle(u"Un titre de plusieurs mots"));
  EXPECT_FALSE(CanShortenTitle(u"Deux mots"));
  EXPECT_FALSE(CanShortenTitle(u"https://example.com/ a b c d"));
}

}  // namespace
}  // namespace bro::ai
