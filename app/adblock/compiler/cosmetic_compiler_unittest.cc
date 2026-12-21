#include "bro/adblock/compiler/cosmetic_compiler.h"

#include <cstdint>
#include <string>
#include <vector>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "bro/adblock/compiler/list_text.h"
#include "bro/adblock/cosmetic_rules.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::adblock {
namespace {

using Line = CosmeticCompiler::Line;

std::string ReadTestFile(const char* name) {
  std::string data;
  EXPECT_TRUE(base::ReadFileToString(
      base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
          .AppendASCII("bro/adblock/testdata")
          .AppendASCII(name),
      &data))
      << name;
  return data;
}

// The same bytes as the script that makes the app's rules. After a change to
// either, from the repository:
//   D=app/adblock/testdata; python3 scripts/adblock_cosmetic.py \
//     $D/cosmetic_expected.dat $D/cosmetic_a.txt $D/cosmetic_b.txt
TEST(CosmeticCompilerTest, SameBytesAsTheScript) {
  CosmeticCompiler compiler;
  compiler.AddList(ValidUtf8(ReadTestFile("cosmetic_a.txt")));
  compiler.AddList(ValidUtf8(ReadTestFile("cosmetic_b.txt")));
  const std::vector<uint8_t> rules = compiler.Build();
  const std::string expected = ReadTestFile("cosmetic_expected.dat");
  ASSERT_FALSE(expected.empty());
  EXPECT_EQ(std::string(rules.begin(), rules.end()), expected);
}

TEST(CosmeticCompilerTest, SaysWhatItKept) {
  CosmeticCompiler compiler;
  EXPECT_EQ(compiler.AddLine(""), Line::kNothing);
  EXPECT_EQ(compiler.AddLine("! comment"), Line::kNothing);
  EXPECT_EQ(compiler.AddLine("example.com##.ad"), Line::kKept);
  EXPECT_EQ(compiler.AddLine("||example.com^"), Line::kSkipped);
  EXPECT_EQ(compiler.AddLine("example.com##.x:has-text(ad)"), Line::kSkipped);
  EXPECT_EQ(compiler.AddLine("example.com##+js(not-ours, x)"),
            Line::kSkipped);
}

// The lists apply their own generic exceptions; the user's reach the page,
// where the lists' selectors are.
TEST(CosmeticCompilerTest, KeepsExceptionsForTheUser) {
  CosmeticCompiler lists;
  lists.AddLine("##.ad");
  lists.AddLine("#@#.ad");
  const std::vector<uint8_t> applied = lists.Build();
  EXPECT_TRUE(CosmeticRules(applied).IsValid());
  EXPECT_TRUE(CosmeticRules(applied).GenericSelectors(".ad").empty());
  EXPECT_FALSE(CosmeticRules(applied).ForDomain("*"));

  CosmeticCompiler user;
  user.AddLine("#@#.ad");
  const std::vector<uint8_t> kept =
      user.Build(CosmeticCompiler::Exceptions::kKept);
  const auto everywhere = CosmeticRules(kept).ForDomain("*");
  ASSERT_TRUE(everywhere);
  EXPECT_EQ(everywhere->unhide, ".ad");
}

TEST(CosmeticCompilerTest, NoRules) {
  CosmeticCompiler compiler;
  const std::vector<uint8_t> rules = compiler.Build();
  EXPECT_TRUE(CosmeticRules(rules).IsValid());
  EXPECT_TRUE(CosmeticRules(rules).IsEmpty());
}

}  // namespace
}  // namespace bro::adblock
