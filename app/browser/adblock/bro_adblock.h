#ifndef BRO_BROWSER_ADBLOCK_BRO_ADBLOCK_H_
#define BRO_BROWSER_ADBLOCK_BRO_ADBLOCK_H_

namespace base {
class FilePath;
}

namespace subresource_filter {
class RulesetService;
}

// Bro's native ad blocker, built on Chromium's subresource filter.
//
// Chromium only turns that filter on for sites Safe Browsing flags as
// abusive, which Bro does not query. Bro activates it on every site instead,
// with the EasyList, EasyPrivacy and Liste FR rules bundled in the app
// (scripts/adblock-lists.sh) or, when more recent, downloaded from Bro's site
// (ListManager), and the user's own. The rules are indexed once per version, in a
// file the renderers map read-only: no per-process copy, no extension.
//
// It blocks requests (ads, trackers), not page elements: hiding elements and
// in-video ads (YouTube) need cosmetic rules and scriptlets, a later step.
// Sites the user allows (the shield's switch) use Chromium's "Ads" site
// setting.
namespace bro::adblock {

// Called when Chromium creates its ruleset service: Bro takes over page
// activation and publishes its rules.
void Start(subresource_filter::RulesetService* service,
           const base::FilePath& user_data_dir);

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_BRO_ADBLOCK_H_
