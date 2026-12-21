#include "bro/adblock/cosmetic_rules.h"

#include <cstdint>
#include <string>
#include <vector>

#include "base/base_paths.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/numerics/byte_conversions.h"
#include "base/path_service.h"
#include "base/rand_util.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::adblock {
namespace {

// Compiled by scripts/adblock_cosmetic.py.
std::vector<uint8_t> TestRules() {
  return base::ReadFileToBytes(
             base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT)
                 .AppendASCII("bro/adblock/testdata/cosmetic_expected.dat"))
      .value_or(std::vector<uint8_t>());
}

void SetU32(std::vector<uint8_t>& data, size_t offset, uint32_t value) {
  base::span(data).subspan(offset).first<4u>().copy_from(
      base::U32ToLittleEndian(value));
}

// Everything the page agent reads; the sum keeps the reads from being
// optimized away.
size_t ReadAll(const std::vector<uint8_t>& data) {
  // A copy of the exact size, for the sanitizers to see a read past it.
  const std::vector<uint8_t> exact(data);
  const CosmeticRules rules(exact);
  size_t sum = 0;
  auto read = [&sum](std::string_view text) {
    for (char c : text) {
      sum += static_cast<uint8_t>(c);
    }
  };
  read(rules.AlwaysSelectors());
  for (const char* key : {".ad", "#banner", "", ".zzz"}) {
    read(rules.GenericSelectors(key));
  }
  for (const char* domain : {"example.com", "a", "", "zzz.com", "*"}) {
    if (const auto found = rules.ForDomain(domain)) {
      read(found->hide);
      read(found->unhide);
      read(found->scriptlets);
    }
  }
  return sum + rules.IsEmpty();
}

TEST(CosmeticRulesTest, ReadsCompiledRules) {
  const std::vector<uint8_t> data = TestRules();
  const CosmeticRules rules(data);
  ASSERT_TRUE(rules.IsValid());
  EXPECT_FALSE(rules.IsEmpty());
  EXPECT_TRUE(rules.GenericSelectors("#banner").contains("#banner"));
  EXPECT_TRUE(rules.GenericSelectors(".not-there").empty());
  const auto domain = rules.ForDomain("example.com");
  ASSERT_TRUE(domain);
  EXPECT_TRUE(domain->hide.contains(".hide-me"));
  EXPECT_FALSE(rules.ForDomain("not-there.com"));
}

TEST(CosmeticRulesTest, RejectsWhatIsNotRules) {
  const CosmeticRules nothing{base::span<const uint8_t>()};
  EXPECT_FALSE(nothing.IsValid());
  EXPECT_TRUE(nothing.IsEmpty());
  EXPECT_FALSE(nothing.ForDomain("example.com"));

  std::vector<uint8_t> data = TestRules();
  ASSERT_GT(data.size(), CosmeticRules::kHeaderSize);
  data[0] = 'X';
  EXPECT_FALSE(CosmeticRules(data).IsValid());
  data = TestRules();
  SetU32(data, 4, CosmeticRules::kVersion + 1);
  EXPECT_FALSE(CosmeticRules(data).IsValid());
}

TEST(CosmeticRulesTest, SurvivesCutData) {
  const std::vector<uint8_t> data = TestRules();
  for (size_t size = 0; size < data.size(); ++size) {
    ReadAll(std::vector<uint8_t>(data.begin(), data.begin() + size));
  }
}

TEST(CosmeticRulesTest, SurvivesWrongCountsAndOffsets) {
  for (size_t field = 8; field < CosmeticRules::kHeaderSize; field += 4) {
    for (uint32_t value : {0u, 1u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFF0u,
                           0xFFFFFFFFu}) {
      std::vector<uint8_t> data = TestRules();
      SetU32(data, field, value);
      ReadAll(data);
    }
  }
  // A count that fits in 32 bits only by wrapping around.
  std::vector<uint8_t> data = TestRules();
  SetU32(data, 16, 0x10000000u);  // × 16 = 2^32.
  EXPECT_FALSE(CosmeticRules(data).IsValid());
}

TEST(CosmeticRulesTest, SurvivesRandomDamage) {
  const std::vector<uint8_t> good = TestRules();
  for (int i = 0; i < 2000; ++i) {
    std::vector<uint8_t> data = good;
    for (int j = 0; j < 8; ++j) {
      data[base::RandIntInclusive(0, static_cast<int>(data.size()) - 1)] =
          static_cast<uint8_t>(base::RandIntInclusive(0, 255));
    }
    ReadAll(data);
  }
}

}  // namespace
}  // namespace bro::adblock
