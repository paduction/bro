#include "bro/browser/spaces/link_rules.h"

#include <algorithm>
#include <utility>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace bro::spaces {

void RegisterLinkRulesPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kLinkRulesPref);
  registry->RegisterBooleanPref(kLittleBroPref, true);
  registry->RegisterBooleanPref(kPinnedLinksLookoutPref, true);
}

std::vector<LinkRule> LoadLinkRules(PrefService* prefs) {
  std::vector<LinkRule> rules;
  for (const base::Value& item : prefs->GetList(kLinkRulesPref)) {
    const base::DictValue* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* kind = dict->FindString("kind");
    const std::string* match = dict->FindString("match");
    const std::string* space = dict->FindString("space");
    if (!kind || !match || !space || match->empty()) {
      continue;
    }
    const std::string* label = dict->FindString("label");
    rules.push_back({*kind == "app" ? LinkRule::Kind::kApp
                                    : LinkRule::Kind::kSite,
                     *match, label ? *label : *match, *space});
  }
  return rules;
}

void SaveLinkRules(PrefService* prefs, const std::vector<LinkRule>& rules) {
  base::ListValue list;
  for (const LinkRule& rule : rules) {
    list.Append(base::DictValue()
                    .Set("kind", rule.kind == LinkRule::Kind::kApp ? "app"
                                                                   : "site")
                    .Set("match", rule.match)
                    .Set("label", rule.label)
                    .Set("space", rule.space_id));
  }
  prefs->SetList(kLinkRulesPref, std::move(list));
}

std::string SiteOf(const GURL& url) {
  std::string host(url.host());
  if (base::StartsWith(host, "www.")) {
    host.erase(0, 4);
  }
  return host;
}

bool IsSameLink(const GURL& link, const GURL& page) {
  if (link == page) {
    return true;
  }
  auto path = [](const GURL& url) {
    std::string path(url.path());
    while (!path.empty() && path.back() == '/') {
      path.pop_back();
    }
    return path;
  };
  if (link.SchemeIsHTTPOrHTTPS() != page.SchemeIsHTTPOrHTTPS() ||
      (!link.SchemeIsHTTPOrHTTPS() && link.scheme() != page.scheme()) ||
      SiteOf(link) != SiteOf(page) || link.port() != page.port() ||
      path(link) != path(page) || link.query() != page.query()) {
    return false;
  }
  // "#/…" and "#!…" are pages of their own in some web apps.
  auto is_route = [](const GURL& url) {
    return url.ref().starts_with('/') || url.ref().starts_with('!');
  };
  return !is_route(link) || link.ref() == page.ref();
}

std::string NormalizeSite(const std::string& text) {
  std::string site = base::ToLowerASCII(
      base::TrimWhitespaceASCII(text, base::TRIM_ALL));
  if (site.empty()) {
    return std::string();
  }
  const GURL url(site.find("://") == std::string::npos ? "https://" + site
                                                       : site);
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.host().empty() ||
      url.host().find('.') == std::string::npos) {
    return std::string();
  }
  return SiteOf(url);
}

std::optional<LinkRule> MatchLinkRule(
    const std::vector<LinkRule>& rules,
    const GURL& url,
    const LinkSource& source,
    const std::vector<std::string>& space_ids) {
  const std::string host = base::ToLowerASCII(url.host());
  for (const LinkRule& rule : rules) {
    if (std::ranges::find(space_ids, rule.space_id) == space_ids.end()) {
      continue;
    }
    if (rule.kind == LinkRule::Kind::kApp) {
      if (!source.bundle_id.empty() && rule.match == source.bundle_id) {
        return rule;
      }
      continue;
    }
    if (host == rule.match || base::EndsWith(host, "." + rule.match)) {
      return rule;
    }
  }
  return std::nullopt;
}

void AddLinkRule(std::vector<LinkRule>& rules, LinkRule rule) {
  std::erase_if(rules, [&](const LinkRule& r) {
    return r.kind == rule.kind && r.match == rule.match;
  });
  // App rules first: "everything from Slack" before a site's rule.
  auto at = rule.kind == LinkRule::Kind::kApp
                ? std::find_if(rules.begin(), rules.end(),
                               [](const LinkRule& r) {
                                 return r.kind != LinkRule::Kind::kApp;
                               })
                : rules.end();
  rules.insert(at, std::move(rule));
}

}  // namespace bro::spaces
