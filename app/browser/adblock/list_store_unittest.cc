#include "bro/browser/adblock/list_store.h"

#include <string>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::adblock {
namespace {

ListManifest::List HelloList() {
  return {"easylist", "lists/easylist.txt", 5, Sha256Hex("hello")};
}

class ListStoreTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.CreateUniqueTempDir()); }

  base::FilePath dir() const { return dir_.GetPath().AppendASCII("Adblock"); }
  ListStore store() const { return ListStore(dir()); }

  base::ScopedTempDir dir_;
};

StoredState TestState() {
  StoredState state;
  state.lists.emplace();
  state.lists->version = "2026.12.18.2154";
  state.lists->bundled_version = "2026.12.01.1000";
  state.lists->texts = {Sha256Hex("hello")};
  state.lists->rules = {Sha256Hex("network"), Sha256Hex("cosmetic")};
  state.user.emplace();
  state.user->text = UserFiltersHash("||ads.example^");
  state.user->rules = {Sha256Hex("user"), std::string()};
  state.user->understood = 1;
  state.user->rejected_lines = {3, 7};
  state.rejected_version = "2026.12.17.2154";
  return state;
}

TEST_F(ListStoreTest, KeepsItsState) {
  EXPECT_FALSE(store().LoadState().lists);
  ASSERT_TRUE(store().SaveState(TestState()));
  const StoredState state = store().LoadState();
  ASSERT_TRUE(state.lists);
  EXPECT_EQ(state.lists->version, "2026.12.18.2154");
  EXPECT_EQ(state.lists->bundled_version, "2026.12.01.1000");
  EXPECT_EQ(state.lists->texts, TestState().lists->texts);
  EXPECT_EQ(state.lists->rules.network, Sha256Hex("network"));
  ASSERT_TRUE(state.user);
  EXPECT_EQ(state.user->text, TestState().user->text);
  EXPECT_TRUE(state.user->rules.cosmetic.empty());
  EXPECT_EQ(state.user->understood, 1u);
  EXPECT_EQ(state.user->rejected_lines, TestState().user->rejected_lines);
  EXPECT_EQ(state.rejected_version, "2026.12.17.2154");
}

TEST_F(ListStoreTest, IgnoresADamagedState) {
  const std::string json = StateToJson(TestState());
  for (size_t size = 0; size < json.size(); ++size) {
    EXPECT_FALSE(StateFromJson(json.substr(0, size)).lists);
  }
  // A path where a hash should be.
  StoredState state = TestState();
  state.lists->rules.network = "../../secret";
  state.user->rules.network = "../../secret";
  const StoredState read = StateFromJson(StateToJson(state));
  EXPECT_FALSE(read.lists);
  EXPECT_FALSE(read.user);
}

TEST_F(ListStoreTest, ChecksListsBothWays) {
  EXPECT_FALSE(store().ReadList(HelloList()));
  EXPECT_FALSE(store().WriteList(HelloList(), "hallo"));
  ASSERT_TRUE(store().WriteList(HelloList(), "hello"));
  EXPECT_EQ(store().ReadList(HelloList()), "hello");
  ASSERT_TRUE(base::WriteFile(dir().AppendASCII("lists").AppendASCII(
                                  Sha256Hex("hello") + ".txt"),
                              "hallo"));
  EXPECT_FALSE(store().ReadList(HelloList()));
}

TEST_F(ListStoreTest, ChecksRules) {
  EXPECT_EQ(store().WriteRules(""), "");
  const auto hash = store().WriteRules("rules");
  ASSERT_TRUE(hash);
  EXPECT_EQ(store().ReadRules(*hash), "rules");
  ASSERT_TRUE(base::WriteFile(store().RulesPath(*hash), "cut"));
  EXPECT_FALSE(store().ReadRules(*hash));
}

TEST_F(ListStoreTest, CombinesAndCleans) {
  const auto lists = store().WriteRules("lists");
  const auto user = store().WriteRules("user");
  const auto old = store().WriteRules("old");
  ASSERT_TRUE(lists && user && old);
  const base::FilePath combined =
      store().Combine(store().RulesPath(*lists), *user, "v1");
  std::string bytes;
  ASSERT_TRUE(base::ReadFileToString(combined, &bytes));
  EXPECT_EQ(bytes, "listsuser");
  // Rules that are not there.
  EXPECT_TRUE(store()
                  .Combine(store().RulesPath(*lists), Sha256Hex("none"), "v2")
                  .empty());

  StoredState state = TestState();
  state.lists->rules = {*lists, *lists};
  state.user->rules = {*user, std::string()};
  store().DeleteUnused(state, "v1");
  EXPECT_TRUE(base::PathExists(combined));
  EXPECT_TRUE(store().ReadRules(*lists));
  EXPECT_TRUE(store().ReadRules(*user));
  EXPECT_FALSE(store().ReadRules(*old));
  store().DeleteUnused(state, "v3");
  EXPECT_FALSE(base::PathExists(combined));
}

}  // namespace
}  // namespace bro::adblock
