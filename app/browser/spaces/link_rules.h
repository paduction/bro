#ifndef BRO_BROWSER_SPACES_LINK_RULES_H_
#define BRO_BROWSER_SPACES_LINK_RULES_H_

#include <optional>
#include <string>
#include <vector>

class GURL;
class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::spaces {

// Links opened from other apps (Mail, Slack...): where they go.
//
// A rule sends them to a Space (Arc's "Air Traffic Control"), by site or by
// the app they come from; the others open in Little Bro (a small window, to
// glance at the page before keeping it) unless kLittleBroPref is off.
//
// List of {kind, match, label, space} dictionaries, first match wins.
inline constexpr char kLinkRulesPref[] = "bro.link_rules";
inline constexpr char kLittleBroPref[] = "bro.little_bro";
// Links clicked in a favorite's or a pinned site's tab (Gmail, Notion) that
// would open a new tab on another site show in the window's Lookout preview
// instead (Arc's Peek), unless off.
inline constexpr char kPinnedLinksLookoutPref[] = "bro.pinned_links_lookout";

struct LinkRule {
  enum class Kind { kSite, kApp };
  Kind kind = Kind::kSite;
  // A site ("figma.com", which also matches its subdomains), or an app's
  // bundle identifier ("com.tinyspeck.slackmacgap").
  std::string match;
  // What the interface shows: the site, or the app's name.
  std::string label;
  std::string space_id;

  bool operator==(const LinkRule&) const = default;
};

// The app a link comes from, when macOS says (empty otherwise).
struct LinkSource {
  std::string bundle_id;
  std::string app_name;
};

void RegisterLinkRulesPrefs(user_prefs::PrefRegistrySyncable* registry);
std::vector<LinkRule> LoadLinkRules(PrefService* prefs);
void SaveLinkRules(PrefService* prefs, const std::vector<LinkRule>& rules);

// The site a rule for `url` matches: its host without "www.".
std::string SiteOf(const GURL& url);
// Whether `page` is still what `link` (a pinned site's) opens: the same
// address, but for http or https, "www.", a final slash and a place in the
// page (#…; not a page of its own, #/…, when the link names one).
bool IsSameLink(const GURL& link, const GURL& page);
// "Figma.com " → "figma.com"; a pasted address gives its site; empty when
// it isn't one.
std::string NormalizeSite(const std::string& text);

// The first rule for `url` from `source` whose Space is in `space_ids`
// (rules of a deleted Space are skipped).
std::optional<LinkRule> MatchLinkRule(const std::vector<LinkRule>& rules,
                                      const GURL& url,
                                      const LinkSource& source,
                                      const std::vector<std::string>& space_ids);

// Adds `rule`, replacing one with the same kind and match.
void AddLinkRule(std::vector<LinkRule>& rules, LinkRule rule);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_LINK_RULES_H_
