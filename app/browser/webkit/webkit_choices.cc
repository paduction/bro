#include "bro/browser/webkit/webkit_choices.h"

#include <algorithm>
#include <optional>
#include <string_view>

#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/webkit/webkit_sites.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "url/gurl.h"

namespace bro::webkit {

namespace {

// The refusals kept: the oldest go.
constexpr size_t kMaxDeclined = 200;

struct Choice {
  std::string site;
  bool on;
};

std::optional<Choice> FindChoice(const base::DictValue& choices,
                                 const GURL& url) {
  // Most people have none.
  if (choices.empty() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  std::string_view host = url.host();
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  while (!host.empty()) {
    if (const std::optional<bool> on = choices.FindBool(host)) {
      return Choice{std::string(host), *on};
    }
    const size_t dot = host.find('.');
    if (dot == std::string_view::npos || url.HostIsIPAddress()) {
      break;
    }
    // "www.deezer.com" is written "deezer.com" among the choices.
    if (!host.starts_with("www.") && IsListedHost(std::string(host))) {
      break;
    }
    host.remove_prefix(dot + 1);
  }
  return std::nullopt;
}

}  // namespace

bool OpensWithWebKit(bool list_on,
                     const base::DictValue& choices,
                     const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  if (const std::optional<Choice> choice = FindChoice(choices, url)) {
    return choice->on;
  }
  return list_on && IsWebKitSite(url);
}

void Choose(bool list_on, base::DictValue& choices, const GURL& url, bool on) {
  const std::optional<Choice> before = FindChoice(choices, url);
  const std::string site = before ? before->site : WebKitSiteName(url);
  if (site.empty()) {
    return;
  }
  choices.Remove(site);
  if (OpensWithWebKit(list_on, choices, url) != on) {
    choices.Set(site, on);
  }
}

bool OpensWithWebKit(const PrefService* prefs, const GURL& url) {
  return prefs && OpensWithWebKit(prefs->GetBoolean(spaces::kWebKitSitesPref),
                                  prefs->GetDict(spaces::kWebKitChoicesPref),
                                  url);
}

void SetOpensWithWebKit(PrefService* prefs, const GURL& url, bool on) {
  ScopedDictPrefUpdate choices(prefs, spaces::kWebKitChoicesPref);
  Choose(prefs->GetBoolean(spaces::kWebKitSitesPref), *choices, url, on);
}

bool IsChosen(const PrefService* prefs, const GURL& url) {
  return FindChoice(prefs->GetDict(spaces::kWebKitChoicesPref), url)
      .has_value();
}

std::vector<std::pair<std::string, bool>> ChosenSites(
    const PrefService* prefs) {
  std::vector<std::pair<std::string, bool>> sites;
  for (const auto [site, on] : prefs->GetDict(spaces::kWebKitChoicesPref)) {
    if (on.is_bool()) {
      sites.emplace_back(site, on.GetBool());
    }
  }
  return sites;
}

void ForgetChoice(PrefService* prefs, const std::string& site) {
  ScopedDictPrefUpdate(prefs, spaces::kWebKitChoicesPref)->Remove(site);
}

bool IsOfferDeclined(const PrefService* prefs, const GURL& url) {
  return std::ranges::contains(prefs->GetList(spaces::kWebKitDeclinedPref),
                               base::Value(WebKitSiteName(url)));
}

void DeclineOffer(PrefService* prefs, const GURL& url) {
  const std::string site = WebKitSiteName(url);
  if (site.empty() || IsOfferDeclined(prefs, url)) {
    return;
  }
  ScopedListPrefUpdate declined(prefs, spaces::kWebKitDeclinedPref);
  if (declined->size() >= kMaxDeclined) {
    declined->erase(declined->begin());
  }
  declined->Append(site);
}

}  // namespace bro::webkit
