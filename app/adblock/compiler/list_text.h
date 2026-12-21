#ifndef BRO_ADBLOCK_COMPILER_LIST_TEXT_H_
#define BRO_ADBLOCK_COMPILER_LIST_TEXT_H_

#include <string>
#include <string_view>

#include "base/functional/function_ref.h"

// Text handling for the filter lists, with Python's rules: what Bro compiles
// on the user's Mac must be what scripts/adblock_cosmetic.py compiles when
// Bro is built.
namespace bro::adblock {

// `text` as valid UTF-8: each wrong sequence becomes U+FFFD.
std::string ValidUtf8(std::string_view text);

// Calls `line` with each line of `text`, without its end ("\n", "\r\n" or
// "\r"). A last line may lack one.
void ForEachLine(std::string_view text,
                 base::FunctionRef<void(std::string_view)> line);

// str.strip() and str.lower(), Unicode included. `text` is valid UTF-8.
std::string_view Strip(std::string_view text);
std::string Lower(std::string_view text);

// The size in bytes of the character of `text` (valid UTF-8) at `index`,
// which is inside `text`; and whether it is one of Python's \w.
size_t CharSize(std::string_view text, size_t index);
bool IsWordChar(std::string_view text, size_t index);

}  // namespace bro::adblock

#endif  // BRO_ADBLOCK_COMPILER_LIST_TEXT_H_
