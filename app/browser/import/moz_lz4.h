#ifndef BRO_BROWSER_IMPORT_MOZ_LZ4_H_
#define BRO_BROWSER_IMPORT_MOZ_LZ4_H_

#include <stdint.h>

#include <optional>
#include <string>

#include "base/containers/span.h"

namespace bro::importer {

// The content of a file Firefox compressed (.jsonlz4: "mozLz40\0", the size
// on 4 bytes, one raw LZ4 block); nullopt when it is not one, or damaged.
std::optional<std::string> DecodeMozLz4(base::span<const uint8_t> file);

// A raw LZ4 block that must give exactly `size` bytes.
std::optional<std::string> DecodeLz4Block(base::span<const uint8_t> block,
                                          size_t size);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_MOZ_LZ4_H_
