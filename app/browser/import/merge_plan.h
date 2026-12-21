#ifndef BRO_BROWSER_IMPORT_MERGE_PLAN_H_
#define BRO_BROWSER_IMPORT_MERGE_PLAN_H_

#include <stddef.h>
#include <stdint.h>

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "bro/browser/import/imported_data.h"

// What of an import is new to Bro: importing again adds nothing twice, and
// nothing Bro has is replaced. `already` counts what it had.
namespace bro::importer {

// A visit: its address and its time, to the second (an exported file's time
// is rounded).
using VisitKey = std::pair<std::string, int64_t>;
VisitKey KeyOf(const GURL& url, base::Time time);
std::vector<ImportedVisit> NewVisits(std::vector<ImportedVisit> visits,
                                     std::set<VisitKey> known,
                                     size_t& already);

// A login: its site (signon realm) and its user name. Of two in the import,
// the one whose password changed last stays. A site the user told Bro never
// to save for is known with an empty name.
using LoginKey = std::pair<std::string, std::u16string>;
std::vector<ImportedLogin> NewLogins(std::vector<ImportedLogin> logins,
                                     const std::set<LoginKey>& known,
                                     size_t& already);

// A cookie's site: "example.com" for ".www.example.com".
std::string CookieSite(std::string_view host_key);
// The cookies of the sites Bro knows nothing of yet. Bro's sign-in to a site
// is made of several cookies: adding some to it could break it.
std::vector<ImportedCookie> NewCookies(std::vector<ImportedCookie> cookies,
                                       const std::set<std::string>& known_sites,
                                       size_t& already_sites);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_MERGE_PLAN_H_
