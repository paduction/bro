#include "bro/browser/boosts/boost_rules.h"

#include <algorithm>
#include <array>

#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace bro::boosts {

namespace {

constexpr int kVersion = 1;
constexpr char kVersionKey[] = "version";
constexpr char kSitesKey[] = "sites";

constexpr std::array<std::pair<Font, std::string_view>, 5> kFonts = {{
    {Font::kSite, "site"},
    {Font::kSystem, "system"},
    {Font::kSerif, "serif"},
    {Font::kMono, "mono"},
    {Font::kRounded, "rounded"},
}};

std::string_view FontName(Font font) {
  for (const auto& [known, name] : kFonts) {
    if (known == font) {
      return name;
    }
  }
  return "site";
}

Font FontFromName(const std::string* name) {
  if (name) {
    for (const auto& [font, key] : kFonts) {
      if (key == *name) {
        return font;
      }
    }
  }
  return Font::kSite;
}

int ReadInt(const base::DictValue& dict,
            std::string_view key,
            int fallback,
            int min,
            int max) {
  const std::optional<int> value = dict.FindInt(key);
  return value ? std::clamp(*value, min, max) : fallback;
}

std::string CutCss(std::string_view css) {
  if (!base::IsStringUTF8(css)) {
    return std::string();
  }
  std::string cut(css);
  if (cut.size() > kMaxCssLength) {
    cut = std::string(base::TruncateUTF8ToByteSize(css, kMaxCssLength));
  }
  return cut;
}

Boost FromDict(const base::DictValue& dict) {
  const Boost defaults;
  Boost boost;
  boost.enabled = dict.FindBool("enabled").value_or(true);
  // Out of its circle: no hue, rather than another one.
  const int hue = dict.FindInt("hue").value_or(kNoHue);
  boost.hue = hue >= 0 && hue < 360 ? hue : kNoHue;
  boost.tint = ReadInt(dict, "tint", defaults.tint, 0, 100);
  boost.brightness = ReadInt(dict, "brightness", defaults.brightness,
                             kMinBrightness, kMaxBrightness);
  boost.contrast = ReadInt(dict, "contrast", defaults.contrast, kMinContrast,
                           kMaxContrast);
  boost.dark = dict.FindBool("dark").value_or(false);
  boost.font = FontFromName(dict.FindString("font"));
  boost.text_size = ReadInt(dict, "text_size", defaults.text_size,
                            kMinTextSize, kMaxTextSize);
  if (const base::ListValue* hidden = dict.FindList("hidden")) {
    for (const base::Value& item : *hidden) {
      const base::DictValue* element = item.GetIfDict();
      const std::string* selector =
          element ? element->FindString("selector") : nullptr;
      const std::string* label =
          element ? element->FindString("label") : nullptr;
      if (selector) {
        AddHidden(boost, *selector, label ? *label : std::string());
      }
    }
  }
  if (const std::string* css = dict.FindString("css")) {
    boost.css = CutCss(*css);
  }
  return boost;
}

// Only what is not the default, to keep the preference small.
base::DictValue ToDict(const Boost& boost) {
  const Boost defaults;
  base::DictValue dict;
  if (!boost.enabled) {
    dict.Set("enabled", false);
  }
  auto set_int = [&dict](std::string_view key, int value, int fallback) {
    if (value != fallback) {
      dict.Set(key, value);
    }
  };
  set_int("hue", boost.hue, defaults.hue);
  set_int("tint", boost.tint, defaults.tint);
  set_int("brightness", boost.brightness, defaults.brightness);
  set_int("contrast", boost.contrast, defaults.contrast);
  set_int("text_size", boost.text_size, defaults.text_size);
  if (boost.dark) {
    dict.Set("dark", true);
  }
  if (boost.font != Font::kSite) {
    dict.Set("font", FontName(boost.font));
  }
  if (!boost.hidden.empty()) {
    base::ListValue hidden;
    for (const HiddenElement& element : boost.hidden) {
      hidden.Append(base::DictValue()
                        .Set("selector", element.selector)
                        .Set("label", element.label));
    }
    dict.Set("hidden", std::move(hidden));
  }
  if (std::string css = CutCss(boost.css); !css.empty()) {
    dict.Set("css", std::move(css));
  }
  return dict;
}

}  // namespace

Boost::Boost() = default;
Boost::Boost(const Boost&) = default;
Boost::Boost(Boost&&) = default;
Boost& Boost::operator=(const Boost&) = default;
Boost& Boost::operator=(Boost&&) = default;
Boost::~Boost() = default;
bool Boost::operator==(const Boost&) const = default;

bool Boost::IsEmpty() const {
  return !has_tint() && brightness == 100 && contrast == 100 && !dark &&
         font == Font::kSite && text_size == 100 && hidden.empty() &&
         base::TrimWhitespaceASCII(css, base::TRIM_ALL).empty();
}

std::string SiteOf(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  std::string host(url.host());
  if (host.ends_with('.')) {
    host.pop_back();
  }
  if (host == "chromewebstore.google.com" ||
      (host == "chrome.google.com" && url.path().starts_with("/webstore"))) {
    return std::string();
  }
  // "www.com" is a site of its own.
  constexpr std::string_view kWww = "www.";
  if (host.starts_with(kWww) &&
      host.find('.', kWww.size()) != std::string::npos) {
    host.erase(0, kWww.size());
  }
  return host;
}

std::optional<Boost> FindBoost(const base::DictValue& pref,
                               std::string_view site) {
  const base::DictValue* sites =
      site.empty() ? nullptr : pref.FindDict(kSitesKey);
  const base::DictValue* dict = sites ? sites->FindDict(site) : nullptr;
  if (!dict) {
    return std::nullopt;
  }
  return FromDict(*dict);
}

std::vector<std::pair<std::string, Boost>> AllBoosts(
    const base::DictValue& pref) {
  std::vector<std::pair<std::string, Boost>> boosts;
  if (const base::DictValue* sites = pref.FindDict(kSitesKey)) {
    for (const auto [site, value] : *sites) {
      if (const base::DictValue* dict = value.GetIfDict();
          dict && !site.empty()) {
        boosts.emplace_back(site, FromDict(*dict));
      }
    }
  }
  return boosts;
}

std::optional<base::DictValue> WithBoost(const base::DictValue& pref,
                                         std::string_view site,
                                         const Boost& boost) {
  base::DictValue changed = pref.Clone();
  // A newer Bro's stays its own.
  changed.Set(kVersionKey,
              std::max(kVersion, pref.FindInt(kVersionKey).value_or(0)));
  base::DictValue* sites = changed.FindDict(kSitesKey);
  if (!sites) {
    changed.Set(kSitesKey, base::DictValue());
    sites = changed.FindDict(kSitesKey);
  }
  if (site.empty() || boost.IsEmpty()) {
    sites->Remove(site);
    return changed;
  }
  if (!sites->contains(site) && sites->size() >= kMaxSites) {
    return std::nullopt;
  }
  sites->Set(site, ToDict(boost));
  return changed;
}

bool IsSafeSelector(std::string_view selector) {
  if (selector.empty() || selector.size() > kMaxSelectorLength ||
      !base::IsStringUTF8(selector) ||
      selector != base::TrimWhitespaceASCII(selector, base::TRIM_ALL)) {
    return false;
  }
  bool quoted = false;
  int brackets = 0;
  int parentheses = 0;
  // Where the element itself starts, after those it is in.
  size_t subject = 0;
  for (size_t i = 0; i < selector.size(); ++i) {
    const char c = selector[i];
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
      return false;
    }
    switch (c) {
      // Would end the rule, start another or a comment, or escape a quote.
      case '{':
      case '}':
      case ';':
      case '@':
      case '<':
      case '\\':
      case '\'':
        return false;
      case '"':
        quoted = !quoted;
        continue;
      default:
        break;
    }
    if (quoted) {
      continue;
    }
    if (c == '/' || c == ',') {
      return false;
    }
    if (c == ' ' || c == '>' || c == '+' || c == '~') {
      subject = i + 1;
    }
    brackets += c == '[' ? 1 : c == ']' ? -1 : 0;
    parentheses += c == '(' ? 1 : c == ')' ? -1 : 0;
    if (brackets < 0 || parentheses < 0) {
      return false;
    }
  }
  if (quoted || brackets || parentheses) {
    return false;
  }
  // The whole page, or every element of something.
  const std::string last = base::ToLowerASCII(selector.substr(subject));
  return !last.empty() && last != "html" && last != "body" &&
         last != ":root" && !last.starts_with('*');
}

std::string CleanLabel(std::string_view label) {
  if (!base::IsStringUTF8(label)) {
    return std::string();
  }
  std::u16string line = base::UTF8ToUTF16(label);
  for (char16_t& c : line) {
    // Controls, and those that turn the text around.
    if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (c >= 0x200E && c <= 0x200F) ||
        (c >= 0x2028 && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) {
      c = u' ';
    }
  }
  line = base::CollapseWhitespace(line,
                                  /*trim_sequences_with_line_breaks=*/true);
  if (line.size() > kMaxLabelLength) {
    line.resize(kMaxLabelLength - 1);
    // Not in the middle of an emoji.
    if (!line.empty() && (line.back() & 0xFC00) == 0xD800) {
      line.pop_back();
    }
    line += u'…';
  }
  return base::UTF16ToUTF8(line);
}

bool AddHidden(Boost& boost,
               std::string_view selector,
               std::string_view label) {
  if (!IsSafeSelector(selector) || boost.hidden.size() >= kMaxHidden ||
      std::ranges::find(boost.hidden, selector, &HiddenElement::selector) !=
          boost.hidden.end()) {
    return false;
  }
  boost.hidden.push_back({std::string(selector), CleanLabel(label)});
  return true;
}

}  // namespace bro::boosts
