#ifndef BRO_ADBLOCK_COMPILER_FILTER_COMPILER_H_
#define BRO_ADBLOCK_COMPILER_FILTER_COMPILER_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"

namespace bro::adblock {

// A filter list's text. Its network rules are counted as trackers
// (EasyPrivacy) or as ads (the others) by the shield.
struct FilterListText {
  std::string_view text;
  bool trackers = false;
};

struct CompiledFilters {
  CompiledFilters();
  CompiledFilters(CompiledFilters&&);
  CompiledFilters& operator=(CompiledFilters&&);
  ~CompiledFilters();

  // For Chromium's subresource filter: an unindexed ruleset. Rulesets can be
  // put end to end. Empty without a network rule.
  std::string network;
  // For Bro's page agent (CosmeticRules).
  std::vector<uint8_t> cosmetic;

  // Rules kept, and the lines Bro could not use (from 1; the user's rules
  // only: the lists always have some).
  uint32_t understood = 0;
  std::vector<uint32_t> rejected_lines;
};

// What scripts/adblock-lists.sh does when Bro is built.
CompiledFilters CompileLists(base::span<const FilterListText> lists);

// The user's rules ("Mes filtres"), one per line, compiled apart: they go on
// top of the lists, downloaded or not.
CompiledFilters CompileUserFilters(std::string_view text);

}  // namespace bro::adblock

#endif  // BRO_ADBLOCK_COMPILER_FILTER_COMPILER_H_
