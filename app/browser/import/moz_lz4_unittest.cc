#include "bro/browser/import/moz_lz4.h"

#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

std::optional<std::string> Decode(std::string_view file) {
  return DecodeMozLz4(base::as_byte_span(file));
}

// "mozLz40\0", then the size.
std::string Header(char size) {
  return std::string("mozLz40\0", 8) + size + std::string(3, '\0');
}

TEST(MozLz4Test, Literals) {
  EXPECT_EQ("abc", Decode(Header(3) + "\x30" + "abc"));
}

TEST(MozLz4Test, OverlappingMatch) {
  // "ab", then 6 bytes from 2 back, then "xyzzy".
  EXPECT_EQ("abababab" "xyzzy",
            Decode(Header(13) + "\x22" + "ab" + std::string("\x02\x00", 2) +
                   "\x50" + "xyzzy"));
}

TEST(MozLz4Test, LongLengths) {
  // 15 + 5 literals; "a", then 4 + 15 + 1 more.
  EXPECT_EQ(std::string(20, 'b'),
            Decode(Header(20) + "\xF0\x05" + std::string(20, 'b')));
  EXPECT_EQ(std::string(21, 'a'),
            Decode(Header(21) + "\x1F" + "a" + std::string("\x01\x00", 2) +
                   "\x01"));
}

TEST(MozLz4Test, Damaged) {
  EXPECT_FALSE(Decode(""));
  EXPECT_FALSE(Decode("{\"spaces\": []}"));
  // Cut short, longer than said, or pointing before its start.
  EXPECT_FALSE(Decode(Header(3) + "\x30" + "ab"));
  EXPECT_FALSE(Decode(Header(2) + "\x30" + "abc"));
  EXPECT_FALSE(Decode(Header(9) + "\x30" + "abc"));
  EXPECT_FALSE(
      Decode(Header(9) + "\x10" + "a" + std::string("\x05\x00", 2)));
  EXPECT_FALSE(
      Decode(Header(9) + "\x10" + "a" + std::string("\x00\x00", 2)));
  EXPECT_FALSE(Decode(Header(9) + "\x10" + "a" + "\x01"));
  EXPECT_FALSE(Decode(Header(100) + "\xF0\xFF\xFF"));
  // A size beyond all reason.
  EXPECT_FALSE(Decode(std::string("mozLz40\0\xFF\xFF\xFF\xFF", 12) + "\x10" +
                      "a"));
}

}  // namespace
}  // namespace bro::importer
