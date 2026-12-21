#ifndef BRO_BROWSER_UI_FORGET_SITE_H_
#define BRO_BROWSER_UI_FORGET_SITE_H_

#include <string>
#include <vector>

#include "base/functional/callback_forward.h"

class GURL;
class Profile;

// "Oublier ce site" (Brave's Shred, Firefox's "Forget About This Site"): a
// site's cookies, site data (storage, service workers…), cache and history,
// gone, as if it had never been visited; the other sites keep theirs.
namespace bro {

// The site `url` belongs to, as forgotten: its registrable domain
// ("www.lemonde.fr" → "lemonde.fr"), else its host; empty for a page that is
// not a website (chrome://, a file).
std::string ForgetSiteDomain(const GURL& url);

// Forgets `domain` (ForgetSiteDomain()) and its subdomains in `profile`: in
// the profile's own storage and in the Spaces' `partitions`
// (space_partitions.h), its history, and the recently closed tabs' pages of
// it. `done` runs once everything is cleared.
void ForgetSite(Profile* profile,
                const std::string& domain,
                const std::vector<std::string>& partitions,
                base::OnceClosure done);

}  // namespace bro

#endif  // BRO_BROWSER_UI_FORGET_SITE_H_
