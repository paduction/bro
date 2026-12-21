#include "bro/browser/ai/link_safety.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::ai {
namespace {

LinkRefusal Refusal(const char* url, std::u16string_view text = u"") {
  return RefusalFor(GURL(url), text);
}

TEST(LinkSafetyTest, OrdinaryPages) {
  for (const char* url : {
           "https://www.lemonde.fr/",
           "https://fr.wikipedia.org/wiki/Lisbonne",
           "http://example.com/a?page=2&lang=fr",
           "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
           "https://support.apple.com/fr-fr/102654",
           "https://shop.example.com/macbook-pro-14-m5-2026-argent-512-go",
           "https://example.com/how-to-delete-a-file-on-your-mac",
           "https://example.com/recherche?q=casque+sans+fil",
       }) {
    EXPECT_EQ(LinkRefusal::kNone, Refusal(url)) << url;
  }
  EXPECT_EQ(LinkRefusal::kNone,
            Refusal("https://example.com/aide/12",
                    u"Comment supprimer un fichier de votre Mac"));
}

TEST(LinkSafetyTest, NotPublic) {
  for (const char* url : {
           "file:///etc/passwd",
           "javascript:alert(1)",
           "data:text/html,a",
           "http://localhost/",
           "http://app.localhost/",
           "http://127.0.0.1/",
           "http://192.168.1.1/reboot",
           "http://10.0.0.1/",
           "http://[::1]/",
           "http://8.8.8.8/",
           "http://2130706433/",  // 127.0.0.1, written as a number.
           "http://nas/",
           "http://imprimante.local/",
           "https://example.com:8443/",
           "http://example.com:443/",
           "https://moi:secret@example.com/",
           "",
       }) {
    EXPECT_EQ(LinkRefusal::kNotPublic, Refusal(url)) << url;
  }
  EXPECT_EQ(LinkRefusal::kNotPublic,
            RefusalFor(GURL("https://example.com/" + std::string(3000, 'a')),
                       u""));
}

TEST(LinkSafetyTest, LinksThatAct) {
  for (const char* url : {
           "https://example.com/logout",
           "https://example.com/users/sign_out",
           "https://example.com/Log-Out/",
           "https://example.com/d%C3%A9connexion",
           "https://example.com/compte/supprimer",
           "https://example.com/post/12/delete",
           "https://example.com/index.php?action=delete&id=3",
           "https://example.com/?unsubscribe=1",
           "https://example.com/newsletter/unsubscribe?u=12",
           "https://click.example.com/a",
           "https://example.com/add-to-cart/12",
           "https://example.com/verify?u=1",
       }) {
    EXPECT_EQ(LinkRefusal::kActs, Refusal(url)) << url;
  }
  EXPECT_EQ(LinkRefusal::kActs,
            Refusal("https://example.com/a/12", u"Se désabonner"));
  EXPECT_EQ(LinkRefusal::kActs, Refusal("https://example.com/x", u" DELETE "));
}

TEST(LinkSafetyTest, LinksWithACode) {
  for (const char* url : {
           "https://example.com/a?token=abc",
           "https://example.com/a?reset_token=1",
           "https://example.com/a?code=1234",
           "https://example.com/a?X-Amz-Signature=00",
           "https://example.com/i/4f9a8b7c6d5e4f3a2b1c0d9e8f7a6b5c",
           "https://example.com/a?u=4f9a8b7c6d5e4f3a2b1c0d9e8f",
           "https://example.com/a?u=123e4567-e89b-12d3-a456-426614174000",
       }) {
    EXPECT_EQ(LinkRefusal::kSecret, Refusal(url)) << url;
  }
}

TEST(LinkSafetyTest, SignIn) {
  EXPECT_TRUE(IsSignInAddress(GURL("https://example.com/login?next=/a")));
  EXPECT_TRUE(IsSignInAddress(GURL("https://example.com/users/sign_in")));
  EXPECT_TRUE(IsSignInAddress(GURL("https://accounts.google.com/v3/")));
  EXPECT_TRUE(IsSignInAddress(GURL("https://example.com/connexion")));
  EXPECT_FALSE(IsSignInAddress(GURL("https://example.com/")));
  EXPECT_FALSE(
      IsSignInAddress(GURL("https://example.com/fix-a-login-that-fails")));
}

}  // namespace
}  // namespace bro::ai
