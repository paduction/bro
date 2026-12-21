#ifndef BRO_BROWSER_WEBKIT_WEBKIT_OFFER_RULES_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_OFFER_RULES_H_

namespace bro::webkit {

// What is known of a Chromium page that was refused Widevine, some seconds
// after (ui/webkit_offer.h).
struct OfferSignals {
  // The refusals right after a click or a key, the user's likely "play".
  int refusals_after_click = 0;
  // The user clicked in the page, at the refusal or since.
  bool clicked = false;
  // Something plays, in the page or its frames.
  bool playing = false;
  // A player that shows ended on an error (its format, its decoding).
  bool failed = false;
  // How many looks in a row found a player asked to play with nothing to.
  int waiting_looks = 0;
  // The pointer is over a large player without any source.
  bool empty_under_pointer = false;
};

// Whether to offer the page with macOS's engine. Many sites ask for Widevine
// without needing it (ads, statistics, players getting ready): a refusal alone
// never counts, only one with a player that doesn't start.
bool ShouldOffer(const OfferSignals& signals);

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_OFFER_RULES_H_
