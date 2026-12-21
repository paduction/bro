#include "bro/browser/ui/invite_code.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::invites {
namespace {

GURL Site() {
  return GURL("https://browith.me/");
}

TEST(InviteCodeTest, New) {
  const std::string code = NewCode();
  EXPECT_TRUE(IsCode(code));
  EXPECT_NE(code, NewCode());
  EXPECT_FALSE(IsCode(""));
  EXPECT_FALSE(IsCode("k7m2p9qxr"));
  EXPECT_FALSE(IsCode("k7m2p9qxrtt"));
  EXPECT_FALSE(IsCode("K7M2P9QXRT"));
  EXPECT_FALSE(IsCode("k7m2p9qxr0"));
}

TEST(InviteCodeTest, Link) {
  const GURL link = LinkFor(Site(), "k7m2p9qxrt");
  EXPECT_EQ(link.spec(), "https://browith.me/i/k7m2p9qxrt");
  EXPECT_EQ(CodeInLink(Site(), link), "k7m2p9qxrt");
  EXPECT_EQ(CodeInLink(Site(), GURL("https://browith.me/i/k7m2p9qxrt/?x=1")),
            "k7m2p9qxrt");
  EXPECT_EQ(CodeInLink(Site(), GURL("https://example.org/i/k7m2p9qxrt")), "");
  EXPECT_EQ(CodeInLink(Site(), GURL("https://browith.me/faq/")), "");
  EXPECT_EQ(CodeInLink(Site(), GURL("https://browith.me/i/")), "");
  EXPECT_EQ(CodeInLink(Site(), GURL()), "");
}

TEST(InviteCodeTest, FileName) {
  const std::string name = "Bro-2026.12.20-arm64-1a2b3c4d-i-k7m2p9qxrt";
  EXPECT_EQ(CodeInFileName(name + ".dmg"), "k7m2p9qxrt");
  EXPECT_EQ(CodeInFileName(name + " (1).dmg"), "k7m2p9qxrt");
  EXPECT_EQ(CodeInFileName(name + "-2.dmg"), "k7m2p9qxrt");
  EXPECT_EQ(CodeInFileName(name + "a.dmg"), "");
  EXPECT_EQ(CodeInFileName("Bro-2026.12.20-arm64-1a2b3c4d.dmg"), "");
  EXPECT_EQ(CodeInFileName("Other-i-k7m2p9qxrt.dmg"), "");
  EXPECT_EQ(CodeInFileName(name + ".zip"), "");
  EXPECT_EQ(CodeInFileName("Bro-i-.dmg"), "");
}

}  // namespace
}  // namespace bro::invites
