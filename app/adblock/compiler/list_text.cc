#include "bro/adblock/compiler/list_text.h"

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "base/strings/utf_string_conversions.h"
#include "third_party/icu/source/common/unicode/locid.h"
#include "third_party/icu/source/common/unicode/uchar.h"
#include "third_party/icu/source/common/unicode/unistr.h"

namespace bro::adblock {

namespace {

// The character of `text` at `index`, which moves to the next one.
base_icu::UChar32 NextChar(std::string_view text, size_t& index) {
  base_icu::UChar32 c = 0;
  if (!base::ReadUnicodeCharacter(text, &index, &c)) {
    c = 0xFFFD;  // Not in valid UTF-8; neither a space nor a word character.
  }
  ++index;  // ReadUnicodeCharacter() stops on the last byte read.
  return c;
}

// str.isspace(): base's own lists leave out U+001C to U+001F.
bool IsSpace(base_icu::UChar32 c) {
  return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 ||
         c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
         c == 0x3000;
}

bool IsContinuation(char c) {
  return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

}  // namespace

std::string ValidUtf8(std::string_view text) {
  if (base::IsStringUTF8AllowingNoncharacters(text)) {
    return std::string(text);
  }
  return base::UTF16ToUTF8(base::UTF8ToUTF16(text));
}

void ForEachLine(std::string_view text,
                 base::FunctionRef<void(std::string_view)> line) {
  while (!text.empty()) {
    const size_t end = text.find_first_of("\r\n");
    line(text.substr(0, end));
    if (end == std::string_view::npos) {
      return;
    }
    const bool two = text.substr(end, 2) == "\r\n";
    text.remove_prefix(end + (two ? 2 : 1));
  }
}

std::string_view Strip(std::string_view text) {
  while (!text.empty()) {
    size_t next = 0;
    if (!IsSpace(NextChar(text, next))) {
      break;
    }
    text.remove_prefix(next);
  }
  while (!text.empty()) {
    size_t last = text.size() - 1;
    while (last > 0 && IsContinuation(text[last])) {
      --last;
    }
    size_t index = last;
    if (!IsSpace(NextChar(text, index))) {
      break;
    }
    text = text.substr(0, last);
  }
  return text;
}

std::string Lower(std::string_view text) {
  if (base::IsStringASCII(text)) {
    return base::ToLowerASCII(text);
  }
  // The root locale: the same on every Mac, whatever its language.
  std::string lower;
  icu::UnicodeString::fromUTF8(text)
      .toLower(icu::Locale::getRoot())
      .toUTF8String(lower);
  return lower;
}

size_t CharSize(std::string_view text, size_t index) {
  size_t end = index + 1;
  while (end < text.size() && IsContinuation(text[end])) {
    ++end;
  }
  return end - index;
}

bool IsWordChar(std::string_view text, size_t index) {
  const char c = text[index];
  if (base::IsAsciiAlphaNumeric(c) || c == '_') {
    return true;
  }
  if (static_cast<unsigned char>(c) < 0x80) {
    return false;
  }
  // \w: letters, digits and numbers (not combining marks).
  return (U_GET_GC_MASK(NextChar(text, index)) &
          (U_GC_L_MASK | U_GC_N_MASK)) != 0;
}

}  // namespace bro::adblock
