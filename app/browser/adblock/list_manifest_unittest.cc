#include "bro/browser/adblock/list_manifest.h"

#include <string>
#include <string_view>

#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::adblock {
namespace {

constexpr std::string_view kHash =
    "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824";

// As site/static/adblock/update.php writes it.
std::string Manifest() {
  return R"({"format":1,"version":"2026.12.18.2154","lists":[
    {"id":"easylist","title":"EasyList","path":"lists/easylist-2cf24dba.txt",
     "size":5,"sha256":")" +
         std::string(kHash) + R"("},
    {"id":"easyprivacy","path":"lists/easyprivacy-2cf24dba.txt",
     "size":5,"sha256":")" +
         std::string(kHash) + R"("}]})";
}

std::string With(std::string_view from, std::string_view to) {
  std::string json = Manifest();
  EXPECT_TRUE(json.contains(from));
  base::ReplaceFirstSubstringAfterOffset(&json, 0, from, to);
  return json;
}

TEST(ListManifestTest, ReadsTheManifest) {
  const auto manifest = ParseListManifest(Manifest());
  ASSERT_TRUE(manifest);
  EXPECT_EQ(manifest->version, "2026.12.18.2154");
  ASSERT_EQ(manifest->lists.size(), 2u);
  EXPECT_EQ(manifest->lists[0].path, "lists/easylist-2cf24dba.txt");
  EXPECT_FALSE(manifest->lists[0].trackers());
  EXPECT_TRUE(manifest->lists[1].trackers());
  EXPECT_TRUE(MatchesList(manifest->lists[0], "hello"));
  EXPECT_FALSE(MatchesList(manifest->lists[0], "hallo"));
  EXPECT_FALSE(MatchesList(manifest->lists[0], "hello "));
}

TEST(ListManifestTest, RejectsAnythingElse) {
  EXPECT_FALSE(ParseListManifest(""));
  EXPECT_FALSE(ParseListManifest("<html>404</html>"));
  EXPECT_FALSE(ParseListManifest("[]"));
  EXPECT_FALSE(ParseListManifest(With("\"format\":1", "\"format\":2")));
  EXPECT_FALSE(ParseListManifest(With("2026.12.18.2154", "2026.12.18")));
  EXPECT_FALSE(ParseListManifest(With("2026.12.18.2154", "2026-12-18-2154")));
  EXPECT_FALSE(ParseListManifest(With("\"size\":5", "\"size\":0")));
  EXPECT_FALSE(ParseListManifest(With("\"size\":5", "\"size\":-5")));
  EXPECT_FALSE(ParseListManifest(With("\"size\":5", "\"size\":\"5\"")));
  EXPECT_FALSE(ParseListManifest(With("\"size\":5", "\"size\":5242881")));
  EXPECT_FALSE(ParseListManifest(With("2cf24dba5f", "2CF24DBA5F")));
  EXPECT_FALSE(ParseListManifest(With("2cf24dba5f", "2cf24dba5")));
  // Twice the same list.
  EXPECT_FALSE(
      ParseListManifest(With("\"easyprivacy\"", "\"easylist\"")));
  EXPECT_FALSE(ParseListManifest(Manifest() +
                                 std::string(kMaxManifestSize, ' ')));
}

TEST(ListManifestTest, OnlyFetchesFromTheListsFolder) {
  for (const char* path :
       {"easylist.txt", "/lists/a.txt", "lists/../a.txt", "lists/a/b.txt",
        "lists/a.txt?x", "lists/.txt", "lists/a.js", "lists/A.txt",
        "lists/a%2e.txt", "https://example.com/lists/a.txt",
        "//example.com/lists/a.txt"}) {
    EXPECT_FALSE(
        ParseListManifest(With("lists/easylist-2cf24dba.txt", path)))
        << path;
  }
}

TEST(ListManifestTest, Versions) {
  EXPECT_TRUE(IsListVersion("2026.12.18.2154"));
  EXPECT_FALSE(IsListVersion("2026.12.18.215"));
  EXPECT_FALSE(IsListVersion("2026.12.18.21540"));
  base::Time time;
  ASSERT_TRUE(base::Time::FromUTCString("18 Dec 2026 21:54", &time));
  EXPECT_EQ(ListVersionTime("2026.12.18.2154"), time);
  EXPECT_FALSE(ListVersionTime("2026.13.18.2154"));
  EXPECT_FALSE(ListVersionTime(""));
}

TEST(ListManifestTest, MirrorIsBrosSiteOrThisMac) {
  EXPECT_EQ(MirrorUrl(std::nullopt).spec(), "https://browith.me/adblock/");
  EXPECT_EQ(MirrorUrl("http://127.0.0.1:8123/").spec(),
            "http://127.0.0.1:8123/");
  EXPECT_FALSE(MirrorUrl("http://example.com/").is_valid());
  EXPECT_FALSE(MirrorUrl("https://example.com/").is_valid());
  EXPECT_FALSE(MirrorUrl("http://127.0.0.1.example.com/").is_valid());
  EXPECT_FALSE(MirrorUrl("file:///tmp/").is_valid());
  EXPECT_FALSE(MirrorUrl("").is_valid());
}

TEST(ListManifestTest, WaitsLongerAfterEachFailure) {
  EXPECT_EQ(NextCheckDelay(0), base::Days(1));
  EXPECT_EQ(NextCheckDelay(1), base::Minutes(15));
  EXPECT_EQ(NextCheckDelay(2), base::Minutes(30));
  EXPECT_EQ(NextCheckDelay(3), base::Hours(1));
  EXPECT_EQ(NextCheckDelay(7), base::Hours(16));
  EXPECT_EQ(NextCheckDelay(8), base::Days(1));
  EXPECT_EQ(NextCheckDelay(1000), base::Days(1));
}

}  // namespace
}  // namespace bro::adblock
