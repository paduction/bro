#include "bro/browser/spaces/browser_import.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {
namespace {

// A Chromium "Bookmarks" file, cut down: a bar with a site, a folder and a
// bookmarklet, another bookmark, and no mobile ones.
constexpr char kBookmarks[] = R"json({
  "roots": {
    "bookmark_bar": {"type": "folder", "name": "Bookmarks bar", "children": [
      {"type": "url", "name": "Linear", "url": "https://linear.app/"},
      {"type": "folder", "name": "Docs", "children": [
        {"type": "url", "name": "", "url": "https://wiki.example/page"}
      ]},
      {"type": "url", "name": "Bookmarklet", "url": "javascript:alert(1)"},
      {"type": "folder", "name": "Empty", "children": []}
    ]},
    "other": {"type": "folder", "name": "Other", "children": [
      {"type": "url", "name": "News", "url": "https://news.example/"}
    ]},
    "synced": {"type": "folder", "name": "Mobile", "children": []}
  },
  "version": 1
})json";

TEST(BrowserImportTest, ParsesChromiumBookmarks) {
  std::optional<PinnedTree> tree = ParseChromiumBookmarks(kBookmarks);
  ASSERT_TRUE(tree);
  // The bar's site and folder at the top, then the other bookmarks' folder;
  // no bookmarklet, no empty folder, no empty mobile list.
  ASSERT_EQ(3u, tree->size());
  EXPECT_EQ("Linear", (*tree)[0].title);
  EXPECT_EQ("https://linear.app/", (*tree)[0].url);
  ASSERT_TRUE((*tree)[1].is_folder());
  EXPECT_EQ("Docs", (*tree)[1].title);
  EXPECT_FALSE((*tree)[1].expanded);
  ASSERT_EQ(1u, (*tree)[1].children.size());
  // A site without a name is named after its host.
  EXPECT_EQ("wiki.example", (*tree)[1].children[0].title);
  ASSERT_TRUE((*tree)[2].is_folder());
  ASSERT_EQ(1u, (*tree)[2].children.size());
  EXPECT_EQ("https://news.example/", (*tree)[2].children[0].url);

  EXPECT_EQ((std::vector<GURL>{GURL("https://linear.app/"),
                               GURL("https://wiki.example/page"),
                               GURL("https://news.example/")}),
            SiteUrls(*tree));
}

TEST(BrowserImportTest, RejectsOtherFiles) {
  EXPECT_FALSE(ParseChromiumBookmarks("not json"));
  EXPECT_FALSE(ParseChromiumBookmarks(R"({"version": 1})"));
}

TEST(BrowserImportTest, LimitsFolderDepth) {
  // a / b / c / site, and a site in b.
  PinnedEntry c = PinnedEntry::Folder("c");
  c.children.push_back(PinnedEntry::Site("deep", "https://deep.example/"));
  PinnedEntry b = PinnedEntry::Folder("b");
  b.children.push_back(PinnedEntry::Site("in b", "https://b.example/"));
  b.children.push_back(std::move(c));
  PinnedEntry a = PinnedEntry::Folder("a");
  a.children.push_back(std::move(b));
  PinnedTree tree;
  tree.push_back(std::move(a));

  LimitFolderDepth(tree, 2);
  // c is gone: its site went into b, after b's own.
  ASSERT_EQ(1u, tree.size());
  ASSERT_EQ(1u, tree[0].children.size());
  const PinnedEntry& kept_b = tree[0].children[0];
  EXPECT_EQ("b", kept_b.title);
  ASSERT_EQ(2u, kept_b.children.size());
  EXPECT_EQ("https://b.example/", kept_b.children[0].url);
  EXPECT_EQ("https://deep.example/", kept_b.children[1].url);
  EXPECT_FALSE(kept_b.children[1].is_folder());
}

}  // namespace
}  // namespace bro::spaces
