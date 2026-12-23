#include "bro/browser/spaces/link_rules.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::spaces {
namespace {

using Kind = LinkRule::Kind;

TEST(LinkRulesTest, MatchesSiteAndSubdomains) {
  const std::vector<LinkRule> rules = {
      {Kind::kSite, "figma.com", "figma.com", "work"}};
  const std::vector<std::string> spaces = {"perso", "work"};
  EXPECT_EQ(MatchLinkRule(rules, GURL("https://figma.com/file/1"), {}, spaces)
                ->space_id,
            "work");
  EXPECT_TRUE(
      MatchLinkRule(rules, GURL("https://www.figma.com/"), {}, spaces));
  EXPECT_FALSE(
      MatchLinkRule(rules, GURL("https://notfigma.com/"), {}, spaces));
  EXPECT_FALSE(MatchLinkRule(rules, GURL("https://figma.co/"), {}, spaces));
}

TEST(LinkRulesTest, AppRulesNeedTheirApp) {
  const std::vector<LinkRule> rules = {
      {Kind::kApp, "com.tinyspeck.slackmacgap", "Slack", "work"},
      {Kind::kSite, "youtube.com", "youtube.com", "perso"}};
  const std::vector<std::string> spaces = {"perso", "work"};
  const LinkSource slack{"com.tinyspeck.slackmacgap", "Slack"};
  EXPECT_EQ(MatchLinkRule(rules, GURL("https://youtube.com/x"), slack, spaces)
                ->space_id,
            "work");
  EXPECT_EQ(
      MatchLinkRule(rules, GURL("https://youtube.com/x"), {}, spaces)->space_id,
      "perso");
  EXPECT_FALSE(MatchLinkRule(rules, GURL("https://example.com"), {}, spaces));
}

TEST(LinkRulesTest, SkipsDeletedSpaces) {
  const std::vector<LinkRule> rules = {
      {Kind::kSite, "figma.com", "figma.com", "gone"},
      {Kind::kSite, "figma.com", "figma.com", "work"}};
  EXPECT_EQ(MatchLinkRule(rules, GURL("https://figma.com"), {}, {"work"})
                ->space_id,
            "work");
}

TEST(LinkRulesTest, NormalizesSites) {
  EXPECT_EQ(NormalizeSite(" Figma.com "), "figma.com");
  EXPECT_EQ(NormalizeSite("https://www.notion.so/page?x=1"), "notion.so");
  EXPECT_EQ(NormalizeSite("docs.google.com"), "docs.google.com");
  EXPECT_EQ(NormalizeSite("bonjour"), "");
  EXPECT_EQ(NormalizeSite(""), "");
}

TEST(LinkRulesTest, AddReplacesAndPutsAppsFirst) {
  std::vector<LinkRule> rules;
  AddLinkRule(rules, {Kind::kSite, "figma.com", "figma.com", "perso"});
  AddLinkRule(rules, {Kind::kApp, "com.apple.mail", "Mail", "perso"});
  AddLinkRule(rules, {Kind::kSite, "figma.com", "figma.com", "work"});
  ASSERT_EQ(rules.size(), 2u);
  EXPECT_EQ(rules[0].kind, Kind::kApp);
  EXPECT_EQ(rules[1].space_id, "work");
}

TEST(LinkRulesTest, SameLink) {
  auto same = [](const char* link, const char* page) {
    return IsSameLink(GURL(link), GURL(page));
  };
  EXPECT_TRUE(same("https://bro.fr/a?b=1", "https://bro.fr/a?b=1"));
  EXPECT_TRUE(same("http://www.bro.fr", "https://bro.fr/"));
  EXPECT_TRUE(same("https://bro.fr/a", "https://bro.fr/a/#suite"));
  EXPECT_TRUE(same("https://mail.fr/u/0/", "https://mail.fr/u/0/#inbox/12"));
  EXPECT_FALSE(same("https://bro.fr/a", "https://bro.fr/b"));
  EXPECT_FALSE(same("https://bro.fr/a?b=1", "https://bro.fr/a?b=2"));
  EXPECT_FALSE(same("https://bro.fr/", "https://doc.bro.fr/"));
  EXPECT_FALSE(same("http://localhost:1/", "http://localhost:2/"));
  EXPECT_FALSE(same("https://bro.fr/", "file:///bro.fr/"));
  // A web app's pages after the #.
  EXPECT_FALSE(same("https://app.fr/#/home", "https://app.fr/#/settings"));
  EXPECT_TRUE(same("https://app.fr/", "https://app.fr/#/home"));
}

}  // namespace
}  // namespace bro::spaces
