#include "bro/adblock/cosmetic_rules.h"

#include "base/numerics/byte_conversions.h"
#include "base/strings/string_view_util.h"

namespace bro::adblock {

CosmeticRules::CosmeticRules(base::span<const uint8_t> data) : data_(data) {
  if (data_.size() < kHeaderSize ||
      base::as_string_view(data_.first(kMagic.size())) != kMagic ||
      U32(4) != kVersion) {
    return;
  }
  generic_count_ = U32(16);
  generic_offset_ = U32(20);
  domain_count_ = U32(24);
  domain_offset_ = U32(28);
  // In 64 bits: no count nor offset can wrap around.
  valid_ = uint64_t{generic_offset_} +
                   uint64_t{generic_count_} * kGenericEntrySize <=
               data_.size() &&
           uint64_t{domain_offset_} +
                   uint64_t{domain_count_} * kDomainEntrySize <=
               data_.size();
}

bool CosmeticRules::IsEmpty() const {
  return !valid_ ||
         (!generic_count_ && !domain_count_ && AlwaysSelectors().empty());
}

uint32_t CosmeticRules::U32(size_t offset) const {
  return base::U32FromLittleEndian(data_.subspan(offset).first<4u>());
}

std::string_view CosmeticRules::String(size_t offset) const {
  const uint32_t start = U32(offset);
  const uint32_t length = U32(offset + 4);
  if (uint64_t{start} + length > data_.size()) {
    return {};
  }
  return base::as_string_view(data_.subspan(start, length));
}

std::optional<size_t> CosmeticRules::Find(uint32_t count,
                                          uint32_t offset,
                                          size_t entry_size,
                                          std::string_view key) const {
  // Entries are sorted by their key's bytes, as std::string_view compares.
  size_t low = 0;
  size_t high = count;
  while (low < high) {
    const size_t middle = low + (high - low) / 2;
    const size_t entry = offset + middle * entry_size;
    const std::string_view candidate = String(entry);
    if (candidate < key) {
      low = middle + 1;
    } else if (key < candidate) {
      high = middle;
    } else {
      return entry;
    }
  }
  return std::nullopt;
}

std::string_view CosmeticRules::AlwaysSelectors() const {
  return valid_ ? String(8) : std::string_view();
}

std::string_view CosmeticRules::GenericSelectors(std::string_view key) const {
  if (!valid_) {
    return {};
  }
  std::optional<size_t> entry =
      Find(generic_count_, generic_offset_, kGenericEntrySize, key);
  return entry ? String(*entry + 8) : std::string_view();
}

std::optional<CosmeticRules::Domain> CosmeticRules::ForDomain(
    std::string_view domain) const {
  if (!valid_) {
    return std::nullopt;
  }
  std::optional<size_t> entry =
      Find(domain_count_, domain_offset_, kDomainEntrySize, domain);
  if (!entry) {
    return std::nullopt;
  }
  return Domain{.hide = String(*entry + 8),
                .unhide = String(*entry + 16),
                .scriptlets = String(*entry + 24),
                .flags = U32(*entry + 32)};
}

}  // namespace bro::adblock
