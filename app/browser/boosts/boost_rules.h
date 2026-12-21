#ifndef BRO_BROWSER_BOOSTS_BOOST_RULES_H_
#define BRO_BROWSER_BOOSTS_BOOST_RULES_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/values.h"

class GURL;

// "Boosts": what the user changed in a site's look (colors, font, hidden
// elements, CSS), kept from one visit to the next. This file is how they are
// kept; boost_css.h, what they become in the pages.
namespace bro::boosts {

// The profile's: {"version": 1, "sites": {"example.com": {…}}}.
inline constexpr char kBoostsPref[] = "bro.boosts";

// No hue chosen: the site keeps its colors.
inline constexpr int kNoHue = -1;

inline constexpr int kMinBrightness = 50;
inline constexpr int kMaxBrightness = 130;
inline constexpr int kMinContrast = 70;
inline constexpr int kMaxContrast = 150;
inline constexpr int kMinTextSize = 80;
inline constexpr int kMaxTextSize = 160;

// What the preference may hold: a page or a damaged file must not grow it.
inline constexpr size_t kMaxSites = 300;
inline constexpr size_t kMaxHidden = 100;
inline constexpr size_t kMaxSelectorLength = 512;
inline constexpr size_t kMaxLabelLength = 60;
inline constexpr size_t kMaxCssLength = 20000;

// An element hidden by the user: its selector, and the words it is listed by.
struct HiddenElement {
  std::string selector;
  std::string label;
  bool operator==(const HiddenElement&) const = default;
};

enum class Font {
  kSite,
  kSystem,   // San Francisco.
  kSerif,    // New York, where it is installed as a font, or Charter.
  kMono,
  kRounded,
};

struct Boost {
  Boost();
  Boost(const Boost&);
  Boost(Boost&&);
  Boost& operator=(const Boost&);
  Boost& operator=(Boost&&);
  ~Boost();
  bool operator==(const Boost&) const;

  // Off: kept, but not applied.
  bool enabled = true;
  // OKLCH hue (0–359) or kNoHue, and how much of it, in percent.
  int hue = kNoHue;
  int tint = 40;
  int brightness = 100;
  int contrast = 100;
  bool dark = false;
  Font font = Font::kSite;
  int text_size = 100;
  std::vector<HiddenElement> hidden;
  std::string css;

  bool has_tint() const { return hue != kNoHue && tint > 0; }
  // Changes nothing: not worth keeping.
  bool IsEmpty() const;
};

// The site a Boost of `url`'s page is for: its host, "www." aside
// ("www.example.com" and "example.com" share theirs; "mail.example.com" has
// its own). Empty where Bro must not change the page: other schemes (Bro's
// pages, extensions, files) and the Chrome Web Store.
std::string SiteOf(const GURL& url);

// The Boost of `site`, if it has one that can be read. What is damaged in it
// takes its default value.
std::optional<Boost> FindBoost(const base::DictValue& pref,
                               std::string_view site);
// All of them, by site.
std::vector<std::pair<std::string, Boost>> AllBoosts(
    const base::DictValue& pref);
// `pref` with `site`'s Boost replaced, or removed if `boost` is empty. The
// others stay as they are. A new one over kMaxSites is refused (nullopt).
std::optional<base::DictValue> WithBoost(const base::DictValue& pref,
                                         std::string_view site,
                                         const Boost& boost);

// Whether Bro may put `selector` in a style sheet: written by the zap's
// script, but it comes from the page's process. One selector, that cannot
// end its rule nor hide the whole page.
bool IsSafeSelector(std::string_view selector);
// `label` on one line, cut.
std::string CleanLabel(std::string_view label);
// False if it is not safe, already there, or one too many.
bool AddHidden(Boost& boost, std::string_view selector, std::string_view label);

}  // namespace bro::boosts

#endif  // BRO_BROWSER_BOOSTS_BOOST_RULES_H_
