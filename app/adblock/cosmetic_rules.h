#ifndef BRO_ADBLOCK_COSMETIC_RULES_H_
#define BRO_ADBLOCK_COSMETIC_RULES_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "base/memory/raw_span.h"

namespace bro::adblock {

// Compiled cosmetic rules (scripts/adblock_cosmetic.py, see its format, or
// CosmeticCompiler), read in place: lookups are binary searches in memory
// every renderer shares, so none holds a copy of the 15 000 selectors.
//
// Damaged data never crashes a renderer nor is read out of bounds: a table
// that does not fit makes the rules invalid, a string that does not fit
// reads as empty.
//
// Lists are '\n'-separated; a scriptlet is "name\targ\targ".
class CosmeticRules {
 public:
  static constexpr uint32_t kNoCosmetic = 1;  // $elemhide
  static constexpr uint32_t kNoGeneric = 2;   // $generichide

  // The format.
  static constexpr std::string_view kMagic = "BROC";
  static constexpr uint32_t kVersion = 1;
  static constexpr size_t kHeaderSize = 32;
  static constexpr size_t kGenericEntrySize = 16;
  static constexpr size_t kDomainEntrySize = 36;

  struct Domain {
    std::string_view hide;
    std::string_view unhide;
    std::string_view scriptlets;
    uint32_t flags = 0;
  };

  // `data` outlives the rules, and everything they return.
  explicit CosmeticRules(base::span<const uint8_t> data);

  bool IsValid() const { return valid_; }
  // No rule at all (or invalid).
  bool IsEmpty() const;
  // Generic selectors without a class or id: for every page.
  std::string_view AlwaysSelectors() const;
  // Generic selectors that need `key` (".class" or "#id") in the page.
  std::string_view GenericSelectors(std::string_view key) const;
  std::optional<Domain> ForDomain(std::string_view domain) const;

 private:
  uint32_t U32(size_t offset) const;
  std::string_view String(size_t offset) const;
  // Offset of the entry whose first string is `key`, in a table of `count`
  // entries of `entry_size` bytes at `offset`.
  std::optional<size_t> Find(uint32_t count,
                             uint32_t offset,
                             size_t entry_size,
                             std::string_view key) const;

  base::raw_span<const uint8_t> data_;
  bool valid_ = false;
  uint32_t generic_count_ = 0;
  uint32_t generic_offset_ = 0;
  uint32_t domain_count_ = 0;
  uint32_t domain_offset_ = 0;
};

}  // namespace bro::adblock

#endif  // BRO_ADBLOCK_COSMETIC_RULES_H_
