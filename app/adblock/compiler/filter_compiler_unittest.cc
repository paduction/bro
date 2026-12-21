#include "bro/adblock/compiler/filter_compiler.h"

#include <string>
#include <string_view>
#include <vector>

#include "bro/adblock/cosmetic_rules.h"
#include "components/subresource_filter/core/common/unindexed_ruleset.h"
#include "components/url_pattern_index/proto/rules.pb.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/protobuf/src/google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace bro::adblock {
namespace {

using testing::ElementsAre;

std::vector<url_pattern_index::proto::UrlRule> ReadRules(
    const std::string& network) {
  google::protobuf::io::ArrayInputStream input(
      network.data(), static_cast<int>(network.size()));
  subresource_filter::UnindexedRulesetReader reader(&input);
  std::vector<url_pattern_index::proto::UrlRule> rules;
  url_pattern_index::proto::FilteringRules chunk;
  while (reader.ReadNextChunk(&chunk)) {
    for (const auto& rule : chunk.url_rules()) {
      rules.push_back(rule);
    }
  }
  return rules;
}

TEST(FilterCompilerTest, CompilesLists) {
  const FilterListText lists[] = {
      {"[Adblock Plus 2.0]\n! Title\n||ads.example^\n##.ad\n"
       "@@||ads.example/ok$script\n||x.example^$unknown-option\n",
       false},
      {"||tracker.example^$third-party\r\n", true}};
  const CompiledFilters filters = CompileLists(lists);
  const auto rules = ReadRules(filters.network);
  ASSERT_EQ(rules.size(), 3u);
  EXPECT_EQ(rules[0].url_pattern(), "ads.example^");
  EXPECT_EQ(rules[0].bro_list(), 1u);
  EXPECT_EQ(rules[1].semantics(),
            url_pattern_index::proto::RULE_SEMANTICS_ALLOWLIST);
  EXPECT_EQ(rules[2].url_pattern(), "tracker.example^");
  EXPECT_EQ(rules[2].bro_list(), 2u);
  EXPECT_EQ(filters.understood, 4u);
  EXPECT_TRUE(filters.rejected_lines.empty());
  EXPECT_EQ(CosmeticRules(filters.cosmetic).GenericSelectors(".ad"), ".ad");
}

TEST(FilterCompilerTest, CountsTheUsersRules) {
  const CompiledFilters filters = CompileUserFilters(
      "! mine\n"                           // 1
      "||ads.example^\n"                   // 2
      "\n"                                 // 3
      "this is not a rule\n"               // 4
      "example.com##.banner\n"             // 5
      "example.com#?#.x:-abp-has(.y)\n"    // 6
      "example.com##+js(not-ours, x)\n"    // 7
      "#@#.ad\n"                           // 8
      "||ads.example^$unknown-option\n"    // 9
      "||\n"                               // 10
      "*\n");                              // 11
  EXPECT_EQ(filters.understood, 3u);
  EXPECT_THAT(filters.rejected_lines, ElementsAre(4, 6, 7, 9, 10, 11));
  EXPECT_EQ(ReadRules(filters.network).size(), 1u);
}

TEST(FilterCompilerTest, NothingToCompile) {
  const CompiledFilters filters = CompileUserFilters("! only a comment\n");
  EXPECT_TRUE(filters.network.empty());
  EXPECT_TRUE(CosmeticRules(filters.cosmetic).IsEmpty());
  EXPECT_EQ(filters.understood, 0u);
  EXPECT_TRUE(filters.rejected_lines.empty());
}

// The user's rules go after the lists' in one file (ListStore::Combine).
TEST(FilterCompilerTest, RulesetsCanBeJoined) {
  const FilterListText lists[] = {{"||one.example^\n", false}};
  const std::string joined = CompileLists(lists).network +
                             CompileUserFilters("||two.example^").network;
  const auto rules = ReadRules(joined);
  ASSERT_EQ(rules.size(), 2u);
  EXPECT_EQ(rules[0].url_pattern(), "one.example^");
  EXPECT_EQ(rules[1].url_pattern(), "two.example^");
}

}  // namespace
}  // namespace bro::adblock
