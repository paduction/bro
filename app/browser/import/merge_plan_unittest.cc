#include "bro/browser/import/merge_plan.h"

#include <string>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

ImportedLogin Login(const char* realm,
                    const char16_t* name,
                    const char16_t* password,
                    base::Time modified = base::Time()) {
  ImportedLogin login;
  login.signon_realm = realm;
  login.username = name;
  login.password = password;
  login.password_modified = modified;
  return login;
}

TEST(MergePlanTest, Visits) {
  const base::Time time = base::Time::UnixEpoch() + base::Days(20000);
  const GURL a("https://a.example/");
  std::vector<ImportedVisit> visits = {
      {a, u"A", time},
      // The same, to the second.
      {a, u"A", time + base::Milliseconds(3)},
      {a, u"A", time - base::Days(1)},
      {GURL("https://b.example/"), u"B", time},
  };
  size_t already = 0;
  const std::vector<ImportedVisit> added =
      NewVisits(visits, {KeyOf(a, time - base::Days(1))}, already);
  ASSERT_EQ(2u, added.size());
  EXPECT_EQ(2u, already);
  // Again: nothing.
  already = 0;
  EXPECT_TRUE(NewVisits(visits,
                        {KeyOf(a, time), KeyOf(a, time - base::Days(1)),
                         KeyOf(GURL("https://b.example/"), time)},
                        already)
                  .empty());
  EXPECT_EQ(4u, already);
}

TEST(MergePlanTest, LoginsNeverReplaceBros) {
  const base::Time old = base::Time::UnixEpoch() + base::Days(1);
  size_t already = 0;
  const std::vector<ImportedLogin> added = NewLogins(
      {Login("https://a.example/", u"lea", u"autre"),
       Login("https://b.example/", u"lea", u"ancien", old),
       Login("https://b.example/", u"lea", u"nouveau", old + base::Days(9)),
       // Never saved there, the user told Bro.
       Login("https://c.example/", u"", u"x")},
      {{"https://a.example/", u"lea"}, {"https://c.example/", u""}}, already);
  ASSERT_EQ(1u, added.size());
  EXPECT_EQ(u"nouveau", added[0].password);
  EXPECT_EQ(2u, already);
}

TEST(MergePlanTest, CookiesBySite) {
  EXPECT_EQ("example.com", CookieSite(".www.example.com"));
  EXPECT_EQ("example.co.uk", CookieSite("a.example.co.uk"));
  EXPECT_EQ("localhost", CookieSite("localhost"));
  std::vector<ImportedCookie> cookies(4);
  cookies[0].host_key = ".example.com";
  cookies[1].host_key = "www.example.com";
  cookies[2].host_key = ".autre.fr";
  cookies[3].host_key = "autre.fr";
  size_t already = 0;
  const std::vector<ImportedCookie> added =
      NewCookies(cookies, {"example.com"}, already);
  ASSERT_EQ(2u, added.size());
  EXPECT_EQ(".autre.fr", added[0].host_key);
  // One site.
  EXPECT_EQ(1u, already);
}

TEST(MergePlanTest, HistoryUrls) {
  EXPECT_EQ("https://a.example/x",
            HistoryUrl(GURL("https://lea:secret@a.example/x")).spec());
  EXPECT_TRUE(HistoryUrl(GURL("file:///etc/hosts")).is_empty());
  EXPECT_TRUE(HistoryUrl(GURL("https://a.example/" + std::string(9000, 'a')))
                  .is_empty());
}

}  // namespace
}  // namespace bro::importer
