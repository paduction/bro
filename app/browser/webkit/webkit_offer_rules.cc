#include "bro/browser/webkit/webkit_offer_rules.h"

namespace bro::webkit {

bool ShouldOffer(const OfferSignals& signals) {
  if (signals.playing) {
    return false;
  }
  if (signals.failed) {
    return true;
  }
  // Once may be a slow network.
  if (signals.waiting_looks >= 2) {
    return true;
  }
  // Players that ask before they get a source, and stop there.
  if (signals.clicked && signals.empty_under_pointer) {
    return true;
  }
  // Music has no player to see: the user tried twice. Once may be the click
  // on a cookie banner, which starts the page's scripts.
  return signals.refusals_after_click >= 2;
}

}  // namespace bro::webkit
