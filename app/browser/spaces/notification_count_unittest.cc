#include "bro/browser/spaces/notification_count.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::spaces {

TEST(NotificationCountTest, CountsAtTheStart) {
  EXPECT_EQ(3, NotificationCount(u"(3) YouTube"));
  EXPECT_EQ(12, NotificationCount(u"(12) WhatsApp"));
  EXPECT_EQ(99, NotificationCount(u"(99+) Accueil / X"));
  EXPECT_EQ(1, NotificationCount(u"  (1) Discord | #général  "));
  EXPECT_EQ(1234, NotificationCount(u"(1 234) Facebook"));
}

TEST(NotificationCountTest, CountsAfterAWord) {
  EXPECT_EQ(3, NotificationCount(
                   u"Boîte de réception (3) - moi@example.com - Gmail"));
  EXPECT_EQ(2, NotificationCount(u"Inbox (2) | moi | Proton Mail"));
  EXPECT_EQ(5, NotificationCount(u"Inbox (5)"));
  EXPECT_EQ(1240, NotificationCount(u"Inbox (1,240) - Gmail"));
}

TEST(NotificationCountTest, UnreadWithoutCount) {
  EXPECT_EQ(1, NotificationCount(u"* Slack | général | Équipe"));
  EXPECT_EQ(1, NotificationCount(u"! Slack | général | Équipe"));
}

TEST(NotificationCountTest, NoCount) {
  EXPECT_EQ(0, NotificationCount(u""));
  EXPECT_EQ(0, NotificationCount(u"YouTube"));
  EXPECT_EQ(0, NotificationCount(u"Boîte de réception - Gmail"));
  EXPECT_EQ(0, NotificationCount(u"(a) b"));
  EXPECT_EQ(0, NotificationCount(u"(3)"));
  EXPECT_EQ(0, NotificationCount(u"f(3) - test"));
  EXPECT_EQ(0, NotificationCount(u"Le (3) et la suite"));
  EXPECT_EQ(0, NotificationCount(u"*Slack"));
}

}  // namespace bro::spaces
