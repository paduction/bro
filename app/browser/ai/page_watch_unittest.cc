#include "bro/browser/ai/page_watch.h"

#include <string>
#include <utility>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "bro/browser/ai/page_text.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::ai {
namespace {

PageWatch Watch(std::string id, int every, base::Time last_look) {
  PageWatch watch;
  watch.id = std::move(id);
  watch.url = GURL("https://example.com/a");
  watch.every_hours = every;
  watch.last_look = last_look;
  return watch;
}

TEST(PageWatchTest, SavedAndReadBack) {
  const base::Time now = base::Time::FromSecondsSinceUnixEpoch(1'800'000'000);
  PageWatch watch = Watch("a-1", 24, now);
  watch.title = u"Casque étoilé";
  watch.interest = u"le prix";
  watch.paused = true;
  watch.state = PageWatch::State::kSignIn;
  watch.last_change = now - base::Hours(3);
  watch.last_news = u"Le prix passe de 12 € à 10 €.";
  const std::vector<PageWatch> read = ReadPageWatches(WritePageWatches({watch}));
  ASSERT_EQ(1u, read.size());
  EXPECT_EQ(watch.id, read[0].id);
  EXPECT_EQ(watch.url, read[0].url);
  EXPECT_EQ(watch.title, read[0].title);
  EXPECT_EQ(watch.interest, read[0].interest);
  EXPECT_EQ(24, read[0].every_hours);
  EXPECT_TRUE(read[0].paused);
  EXPECT_EQ(PageWatch::State::kSignIn, read[0].state);
  EXPECT_EQ(watch.last_look, read[0].last_look);
  EXPECT_EQ(watch.last_change, read[0].last_change);
  EXPECT_EQ(watch.last_news, read[0].last_news);
}

TEST(PageWatchTest, WrongEntries) {
  base::ListValue list;
  list.Append("texte");
  list.Append(base::DictValue().Set("id", "a"));
  list.Append(base::DictValue().Set("id", "a").Set("url", "file:///etc/a"));
  list.Append(base::DictValue().Set("id", "a").Set("url", "http://10.0.0.1/"));
  list.Append(
      base::DictValue().Set("id", "../a").Set("url", "https://example.com/"));
  list.Append(base::DictValue()
                  .Set("id", "b")
                  .Set("url", "https://example.com/")
                  .Set("every", 0)
                  .Set("state", 99)
                  .Set("look", "hier"));
  const std::vector<PageWatch> read = ReadPageWatches(list);
  ASSERT_EQ(1u, read.size());
  EXPECT_EQ("b", read[0].id);
  EXPECT_EQ(6, read[0].every_hours);
  EXPECT_EQ(PageWatch::State::kOk, read[0].state);
  EXPECT_TRUE(read[0].last_look.is_null());

  const std::vector<PageWatch> many(30, Watch("a", 1, base::Time()));
  EXPECT_EQ(kMaxPageWatches, ReadPageWatches(WritePageWatches(many)).size());
}

TEST(PageWatchTest, NextLook) {
  const base::Time now = base::Time::FromSecondsSinceUnixEpoch(1'800'000'000);
  EXPECT_EQ(nullptr, NextWatch({}, now));
  PageWatch paused = Watch("a", 1, now - base::Days(3));
  paused.paused = true;
  PageWatch stopped = Watch("b", 1, now - base::Days(3));
  stopped.state = PageWatch::State::kSignIn;
  EXPECT_EQ(nullptr, NextWatch({paused, stopped}, now));
  const std::vector<PageWatch> watches = {paused, stopped, Watch("c", 24, now),
                                          Watch("d", 6, now)};
  ASSERT_TRUE(NextWatch(watches, now));
  EXPECT_EQ("d", NextWatch(watches, now)->id);
  EXPECT_EQ(now + base::Hours(6), NextLook(watches[3], now));
  // A failed look is tried again sooner; the clock set back; never looked at.
  PageWatch failed = Watch("e", 24, now);
  failed.state = PageWatch::State::kUnreachable;
  EXPECT_EQ(now + base::Hours(1), NextLook(failed, now));
  EXPECT_EQ(now + base::Hours(6),
            NextLook(Watch("f", 6, now + base::Days(300)), now));
  EXPECT_LT(NextLook(Watch("g", 24, base::Time()), now), now);
}

TEST(PageWatchTest, WhatCanBeWatched) {
  const GURL page("https://example.com/a");
  PageText text;
  text.text = std::string(2000, 'a');
  EXPECT_EQ(Watchable::kYes, WatchableFrom(page, page, 200, text));
  EXPECT_EQ(Watchable::kSignIn, WatchableFrom(page, page, 403, text));
  EXPECT_EQ(Watchable::kSignIn,
            WatchableFrom(page, GURL("https://example.com/login"), 200, text));
  // A long page with a sign-in form in its header is a page.
  text.asks_password = true;
  EXPECT_EQ(Watchable::kYes, WatchableFrom(page, page, 200, text));
  text.text = std::string(500, 'a');
  EXPECT_EQ(Watchable::kSignIn, WatchableFrom(page, page, 200, text));
  text.asks_password = false;
  text.text = "Chargement…";
  EXPECT_EQ(Watchable::kNoText, WatchableFrom(page, page, 200, text));
}

TEST(PageWatchTest, Changes) {
  const TextChange change =
      CompareTexts("Casque\nPrix : 129 €\nEn stock\nil y a 3 minutes",
                   "En stock\nCasque\nPrix : 99 €\nil y a 2 heures");
  EXPECT_EQ("Prix : 129 €", change.before);
  EXPECT_EQ("Prix : 99 €", change.after);
  EXPECT_TRUE(CompareTexts("a\nb", "b\na").empty());
  EXPECT_TRUE(CompareTexts("", "").empty());
  EXPECT_TRUE(CompareTexts("Texte\n12:04\n1 234 vues\n03/12/2026",
                           "Texte\n12:05\n1 240 vues\n04/12/2026")
                  .empty());
  // A line more of the same; a number alone may be a price.
  EXPECT_EQ("Complet", CompareTexts("Complet", "Complet\nComplet").after);
  EXPECT_EQ("99", CompareTexts("129", "99").after);
  // Long ones are cut.
  std::string long_text;
  for (int i = 0; i < 1000; ++i) {
    long_text += "ligne numéro " + std::string(i % 50 + 1, 'x') + "\n";
  }
  EXPECT_LE(CompareTexts("", long_text).after.size(), 2000u);
}

TEST(PageWatchTest, Interest) {
  const TextChange price{"129 €", "99 €"};
  const TextChange stock{"Rupture de stock", "Disponible"};
  EXPECT_TRUE(MatchesInterest(price, u""));
  EXPECT_TRUE(MatchesInterest(price, u"le prix"));
  EXPECT_TRUE(MatchesInterest(price, u"the price"));
  EXPECT_FALSE(MatchesInterest(price, u"la disponibilité"));
  EXPECT_TRUE(MatchesInterest(stock, u"la disponibilité"));
  EXPECT_FALSE(MatchesInterest(stock, u"le prix"));
  EXPECT_FALSE(MatchesInterest({}, u""));
}

}  // namespace
}  // namespace bro::ai
