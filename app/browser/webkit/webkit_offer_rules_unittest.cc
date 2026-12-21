#include "bro/browser/webkit/webkit_offer_rules.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::webkit {

TEST(WebKitOfferRulesTest, AskingIsNotNeeding) {
  EXPECT_FALSE(ShouldOffer({}));
  // A click on a cookie banner started the scripts.
  EXPECT_FALSE(ShouldOffer({.refusals_after_click = 1, .clicked = true}));
  // A large player the user hasn't touched.
  EXPECT_FALSE(ShouldOffer({.empty_under_pointer = true}));
  // A slow network.
  EXPECT_FALSE(ShouldOffer({.clicked = true, .waiting_looks = 1}));
}

TEST(WebKitOfferRulesTest, APlayerThatDoesNotStart) {
  EXPECT_TRUE(ShouldOffer({.failed = true}));
  EXPECT_TRUE(ShouldOffer({.waiting_looks = 2}));
  EXPECT_TRUE(ShouldOffer({.clicked = true, .empty_under_pointer = true}));
  EXPECT_TRUE(ShouldOffer({.refusals_after_click = 2, .clicked = true}));
}

TEST(WebKitOfferRulesTest, NeverWhileItPlays) {
  EXPECT_FALSE(ShouldOffer({.refusals_after_click = 5,
                            .clicked = true,
                            .playing = true,
                            .failed = true,
                            .waiting_looks = 5,
                            .empty_under_pointer = true}));
}

}  // namespace bro::webkit
