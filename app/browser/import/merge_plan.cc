#include "bro/browser/import/merge_plan.h"

#include <algorithm>
#include <functional>

#include "net/base/registry_controlled_domains/registry_controlled_domain.h"

namespace bro::importer {

VisitKey KeyOf(const GURL& url, base::Time time) {
  return {url.spec(), (time - base::Time::UnixEpoch()).InSeconds()};
}

std::vector<ImportedVisit> NewVisits(std::vector<ImportedVisit> visits,
                                     std::set<VisitKey> known,
                                     size_t& already) {
  std::vector<ImportedVisit> added;
  for (ImportedVisit& visit : visits) {
    if (known.insert(KeyOf(visit.url, visit.time)).second) {
      added.push_back(std::move(visit));
    } else {
      ++already;
    }
  }
  return added;
}

std::vector<ImportedLogin> NewLogins(std::vector<ImportedLogin> logins,
                                     const std::set<LoginKey>& known,
                                     size_t& already) {
  std::ranges::stable_sort(logins, std::ranges::greater(),
                           [](const ImportedLogin& login) {
                             return std::max(login.password_modified,
                                             login.created);
                           });
  std::set<LoginKey> seen;
  std::vector<ImportedLogin> added;
  for (ImportedLogin& login : logins) {
    LoginKey key(login.signon_realm, login.username);
    if (known.contains(key)) {
      // Once, however many times the import has it.
      already += seen.insert(std::move(key)).second;
    } else if (seen.insert(std::move(key)).second) {
      added.push_back(std::move(login));
    }
  }
  return added;
}

std::string CookieSite(std::string_view host_key) {
  if (host_key.starts_with('.')) {
    host_key.remove_prefix(1);
  }
  const std::string site =
      net::registry_controlled_domains::GetDomainAndRegistry(
          host_key, net::registry_controlled_domains::
                        INCLUDE_PRIVATE_REGISTRIES);
  // An IP address, or a name of the local network.
  return site.empty() ? std::string(host_key) : site;
}

std::vector<ImportedCookie> NewCookies(std::vector<ImportedCookie> cookies,
                                       const std::set<std::string>& known_sites,
                                       size_t& already_sites) {
  std::set<std::string> kept;
  std::vector<ImportedCookie> added;
  for (ImportedCookie& cookie : cookies) {
    const std::string site = CookieSite(cookie.host_key);
    if (known_sites.contains(site)) {
      already_sites += kept.insert(site).second;
    } else {
      added.push_back(std::move(cookie));
    }
  }
  return added;
}

}  // namespace bro::importer
