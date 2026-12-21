#ifndef BRO_BROWSER_WEBKIT_WEBKIT_CHOICES_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_CHOICES_H_

#include <string>
#include <utility>
#include <vector>

#include "base/values.h"

class GURL;
class PrefService;

namespace bro::webkit {

// Which engine opens a site: what the user chose for it ("Moteur de Safari"
// in the site menu, spaces::kWebKitChoicesPref: {site: whether it does}),
// else the list (webkit_sites.h) while the setting is on
// (spaces::kWebKitSitesPref). A choice holds for the site's subdomains, except
// a player the list names by itself: amazon.fr's isn't music.amazon.fr's.

// Pure, for the tests: `list_on` is the setting.
bool OpensWithWebKit(bool list_on,
                     const base::DictValue& choices,
                     const GURL& url);
// Writes the choice in `choices`, or takes out the one there if what is left
// already says so.
void Choose(bool list_on, base::DictValue& choices, const GURL& url, bool on);

bool OpensWithWebKit(const PrefService* prefs, const GURL& url);
void SetOpensWithWebKit(PrefService* prefs, const GURL& url, bool on);

// Whether the user chose for `url`'s site.
bool IsChosen(const PrefService* prefs, const GURL& url);
// The sites chosen, by name, and whether they open with WebKit.
std::vector<std::pair<std::string, bool>> ChosenSites(
    const PrefService* prefs);
void ForgetChoice(PrefService* prefs, const std::string& site);

// "Non merci" to the offer of the other engine (ui/webkit_offer.h): not
// offered again on that site.
bool IsOfferDeclined(const PrefService* prefs, const GURL& url);
void DeclineOffer(PrefService* prefs, const GURL& url);

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_CHOICES_H_
