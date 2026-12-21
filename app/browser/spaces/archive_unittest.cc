#include "bro/browser/spaces/archive.h"

#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

TEST(ArchiveTest, MergesByDate) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterArchivePrefs(prefs.registry());
  const base::Time now = base::Time::Now();
  AddToArchive(&prefs, {{"https://a.example/", "A", "s", now - base::Days(1)},
                        {"https://b.example/", "B", "s", now - base::Days(5)}});
  const std::vector<ArchivedTab> arcs = {
      {"https://c.example/", "C", "t", now - base::Days(3)},
      {"https://b.example/", "B", "t", now - base::Days(5)},
      {"https://old.example/", "Old", "t", now - base::Days(40)},
  };
  size_t already = 0;
  EXPECT_EQ(1u, MergeIntoArchive(&prefs, arcs, &already));
  EXPECT_EQ(1u, already);
  std::vector<ArchivedTab> all = LoadArchive(&prefs);
  ASSERT_EQ(3u, all.size());
  EXPECT_EQ("https://a.example/", all[0].url);
  EXPECT_EQ("https://c.example/", all[1].url);
  EXPECT_EQ("t", all[1].space_id);
  EXPECT_EQ("https://b.example/", all[2].url);
  EXPECT_EQ("s", all[2].space_id);
  // Again: nothing more.
  EXPECT_EQ(0u, MergeIntoArchive(&prefs, arcs, &already));
  EXPECT_EQ(2u, already);
  EXPECT_EQ(3u, LoadArchive(&prefs).size());
}

TEST(ArchiveTest, KeepsTheMostRecent) {
  sync_preferences::TestingPrefServiceSyncable prefs;
  RegisterArchivePrefs(prefs.registry());
  const base::Time now = base::Time::Now();
  std::vector<ArchivedTab> tabs;
  for (size_t i = 0; i < kArchiveMaxEntries + 20; ++i) {
    tabs.push_back({"https://a.example/" + base::NumberToString(i), "", "",
                    now - base::Minutes(i)});
  }
  size_t already = 0;
  EXPECT_EQ(kArchiveMaxEntries, MergeIntoArchive(&prefs, tabs, &already));
  const std::vector<ArchivedTab> all = LoadArchive(&prefs);
  ASSERT_EQ(kArchiveMaxEntries, all.size());
  EXPECT_EQ("https://a.example/0", all.front().url);
}

}  // namespace
}  // namespace bro::spaces
