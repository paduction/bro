#include "bro/browser/import/moz_lz4.h"

#include <algorithm>
#include <string_view>

#include "base/numerics/byte_conversions.h"
#include "base/strings/string_view_util.h"

namespace bro::importer {

namespace {

constexpr std::string_view kMagic("mozLz40\0", 8);
// A browser's session is a few megabytes.
constexpr size_t kMaxSize = 256 * 1024 * 1024;
// The shortest match of the format.
constexpr size_t kMinMatch = 4;

// The length that starts in a token's 4 bits: at 15, the next bytes add to
// it, up to one below 255.
std::optional<size_t> ReadLength(size_t nibble,
                                 base::span<const uint8_t>& input) {
  size_t length = nibble;
  if (nibble < 15) {
    return length;
  }
  uint8_t byte = 0;
  do {
    if (input.empty() || length > kMaxSize) {
      return std::nullopt;
    }
    byte = input.front();
    input = input.subspan(1u);
    length += byte;
  } while (byte == 255);
  return length;
}

}  // namespace

std::optional<std::string> DecodeLz4Block(base::span<const uint8_t> block,
                                          size_t size) {
  if (size > kMaxSize) {
    return std::nullopt;
  }
  std::string out;
  // The size written in a damaged file can be anything: the output grows
  // with what is really there (a byte gives 255 at most).
  out.reserve(std::min(size, block.size() * 255));
  base::span<const uint8_t> input = block;
  while (!input.empty()) {
    const uint8_t token = input.front();
    input = input.subspan(1u);
    const std::optional<size_t> literals = ReadLength(token >> 4, input);
    if (!literals || *literals > input.size() ||
        *literals > size - out.size()) {
      return std::nullopt;
    }
    out.append(base::as_string_view(input.first(*literals)));
    input = input.subspan(*literals);
    if (input.empty()) {
      // The last sequence has no match.
      break;
    }
    if (input.size() < 2) {
      return std::nullopt;
    }
    const size_t offset = base::U16FromLittleEndian(input.first<2u>());
    input = input.subspan(2u);
    const std::optional<size_t> extra = ReadLength(token & 0x0F, input);
    if (!extra || offset == 0 || offset > out.size()) {
      return std::nullopt;
    }
    const size_t length = *extra + kMinMatch;
    if (length > size - out.size()) {
      return std::nullopt;
    }
    // Byte by byte: a match may overlap what it writes.
    for (size_t i = 0; i < length; ++i) {
      out.push_back(out[out.size() - offset]);
    }
  }
  if (out.size() != size) {
    return std::nullopt;
  }
  return out;
}

std::optional<std::string> DecodeMozLz4(base::span<const uint8_t> file) {
  constexpr size_t kHeaderSize = kMagic.size() + 4;
  if (file.size() < kHeaderSize ||
      base::as_string_view(file.first(kMagic.size())) != kMagic) {
    return std::nullopt;
  }
  const size_t size =
      base::U32FromLittleEndian(file.subspan<kMagic.size(), 4u>());
  return DecodeLz4Block(file.subspan(kHeaderSize), size);
}

}  // namespace bro::importer
