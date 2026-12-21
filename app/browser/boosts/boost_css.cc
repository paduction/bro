#include "bro/browser/boosts/boost_css.h"

#include <algorithm>
#include <array>
#include <cstdint>

#include "base/containers/fixed_flat_set.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "bro/browser/boosts/boost_rules.h"

namespace bro::boosts {

namespace {

// The functions that name a resource. A name that ends like one of them is
// taken for it: "-webkit-image-set", and whatever Blink splits differently.
constexpr auto kLoaders = std::to_array<std::string_view>(
    {"url", "src", "image", "image-set", "element", "paint"});

// The at-rules kept. Not @import, @font-face and @namespace, which name
// resources, nor those that act beyond the page's look.
constexpr std::string_view kBlocked = "bro-blocked";
constexpr auto kAtRules = base::MakeFixedFlatSet<std::string_view>({
    "-webkit-keyframes",
    kBlocked,  // Nothing to Blink: cleaned already.
    "container",
    "keyframes",
    "layer",
    "media",
    "property",
    "scope",
    "starting-style",
    "supports",
});

bool IsNameChar(char c) {
  return base::IsAsciiAlphaNumeric(c) || c == '-' || c == '_' ||
         static_cast<unsigned char>(c) >= 0x80;
}

// The name that starts at `pos`, escapes ("\75rl") read; `pos` ends after it.
std::string ReadName(std::string_view css, size_t& pos) {
  std::string name;
  while (pos < css.size()) {
    if (IsNameChar(css[pos])) {
      name += base::ToLowerASCII(css[pos++]);
      continue;
    }
    if (css[pos] != '\\' || pos + 1 >= css.size() || css[pos + 1] == '\n') {
      break;
    }
    ++pos;
    size_t digits = 0;
    while (digits < 6 && pos + digits < css.size() &&
           base::IsHexDigit(css[pos + digits])) {
      ++digits;
    }
    if (digits == 0) {
      name += base::ToLowerASCII(css[pos++]);
      continue;
    }
    uint32_t code = 0;
    base::HexStringToUInt(css.substr(pos, digits), &code);
    pos += digits;
    // One space ends the escape.
    if (pos < css.size() && base::IsAsciiWhitespace(css[pos])) {
      ++pos;
    }
    if (code < 0x80) {
      name += base::ToLowerASCII(static_cast<char>(code));
    } else {
      name += "\xC2\x80";  // Any other letter: in none of the names.
    }
  }
  return name;
}

std::string CleanLines(std::string_view css, bool* blocked) {
  std::string out;
  out.reserve(css.size());
  size_t pos = 0;
  while (pos < css.size()) {
    const char c = css[pos];
    if (c == '/' && css.substr(pos).starts_with("/*")) {
      const size_t end = css.find("*/", pos + 2);
      const size_t stop = end == std::string_view::npos ? css.size() : end + 2;
      base::StrAppend(&out, {css.substr(pos, stop - pos)});
      pos = stop;
      continue;
    }
    if (c == '"' || c == '\'') {
      // Up to its quote, or the line's end (Blink ends it there too).
      size_t end = pos + 1;
      while (end < css.size() && css[end] != c && css[end] != '\n') {
        end += css[end] == '\\' && end + 1 < css.size() ? 2 : 1;
      }
      end = std::min(end, css.size());
      if (end < css.size() && css[end] == c) {
        ++end;
      }
      base::StrAppend(&out, {css.substr(pos, end - pos)});
      pos = end;
      continue;
    }
    const bool at = c == '@';
    size_t end = at ? pos + 1 : pos;
    const size_t start = end;
    const std::string name = ReadName(css, end);
    if (end == start) {
      out += c;
      ++pos;
      continue;
    }
    const bool function = end < css.size() && css[end] == '(';
    const bool bad =
        at ? !kAtRules.contains(name)
           : function && std::ranges::any_of(kLoaders, [&](auto loader) {
               return name.ends_with(loader);
             });
    if (bad) {
      base::StrAppend(&out, {at ? "@" : "", kBlocked});
      if (blocked) {
        *blocked = true;
      }
    } else {
      base::StrAppend(&out, {css.substr(pos, end - pos)});
    }
    pos = end;
  }
  return out;
}

std::string Clean(std::string_view text, bool* blocked) {
  // What Blink does first, so that both split the text at the same places:
  // an escaped CRLF, for one, does not end a string.
  std::string css;
  css.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
      continue;
    }
    if (text[i] == '\0') {
      css += "\xEF\xBF\xBD";
    } else {
      css += text[i] == '\r' || text[i] == '\f' ? '\n' : text[i];
    }
  }
  return CleanLines(css, blocked);
}

std::string Percent(int percent) {
  return base::StringPrintf("%d.%02d", percent / 100, percent % 100);
}

// A pseudo-element of the root, over the whole page, that clicks go through.
// Nothing of the page's own rules for it stays.
std::string Overlay(std::string_view pseudo, std::string_view declarations) {
  return base::StrCat(
      {"html::", pseudo,
       "{all:initial!important;content:\"\"!important;"
       "display:block!important;position:fixed!important;inset:0!important;"
       "z-index:2147483647!important;pointer-events:none!important;",
       declarations, "}\n"});
}

std::string ColorCss(const Boost& boost) {
  std::string css;
  // First the page's own colors: their light and contrast, and under a tint,
  // less of them, so that the page takes one hue.
  std::string filter;
  if (boost.brightness != 100) {
    base::StrAppend(&filter,
                    {" brightness(", Percent(boost.brightness), ")"});
  }
  if (boost.contrast != 100) {
    base::StrAppend(&filter, {" contrast(", Percent(boost.contrast), ")"});
  }
  if (boost.has_tint()) {
    base::StrAppend(&filter,
                    {" saturate(", Percent(100 - boost.tint * 6 / 10), ")"});
  }
  if (!filter.empty()) {
    css += Overlay("before", base::StrCat({"backdrop-filter:", filter.substr(1),
                                           "!important;"}));
  }
  if (boost.has_tint()) {
    // Over them, the tint: white paper takes it and black text stays black;
    // on a dark page, the other way round.
    const double k = boost.tint / 100.0;
    const std::string color =
        boost.dark ? base::StringPrintf("oklch(%.3f %.3f %d)", 0.08 + 0.24 * k,
                                        0.02 + 0.10 * k, boost.hue)
                   : base::StringPrintf("oklch(%.3f %.3f %d)", 1 - 0.22 * k,
                                        0.17 * k, boost.hue);
    css += Overlay(
        "after",
        base::StrCat({"background:", color, "!important;mix-blend-mode:",
                      boost.dark ? "screen" : "multiply", "!important;"}));
  }
  // Paper stays white.
  return css.empty() ? css : base::StrCat({"@media screen{\n", css, "}\n"});
}

}  // namespace

std::string_view FontFamilies(Font font) {
  // Blink finds neither ui-serif nor ui-rounded, and macOS hides its own New
  // York and SF Rounded from it: those names are Apple's downloads, then come
  // fonts every Mac has.
  switch (font) {
    case Font::kSite:
      return {};
    case Font::kSystem:
      return "system-ui,-apple-system,sans-serif";
    case Font::kSerif:
      return "\"New York\",Charter,Georgia,serif";
    case Font::kMono:
      return "\"SF Mono\",Menlo,Monaco,monospace";
    case Font::kRounded:
      return "\"SF Pro Rounded\",\"Hiragino Maru Gothic ProN\","
             "\"Arial Rounded MT Bold\",sans-serif";
  }
}

std::string MakeCss(const Boost& boost, bool main_frame) {
  if (!boost.enabled) {
    return std::string();
  }
  std::string css;
  if (boost.font != Font::kSite) {
    // Not the icons, which are letters of a font of their own, nor the code
    // and the formulas.
    base::StrAppend(
        &css,
        {"body,body *:not(i,svg,svg *,pre,pre *,code,code *,kbd,samp,tt,math,"
         "math *,[class*=\"icon\" i],[class*=\"glyph\" i],[class*=\"symbol\" "
         "i],[class*=\"fa-\"],[class*=\"katex\" i],[class*=\"mathjax\" i])"
         "{font-family:",
         FontFamilies(boost.font), "!important}\n"});
  }
  for (const HiddenElement& element : boost.hidden) {
    if (IsSafeSelector(element.selector)) {
      base::StrAppend(&css, {element.selector, "{display:none!important}\n"});
    }
  }
  if (main_frame) {
    css += ColorCss(boost);
  }
  // Last: whatever it leaves open closes with the sheet.
  if (!boost.css.empty()) {
    css += Clean(boost.css, nullptr);
  }
  return css;
}

std::string CleanCss(std::string_view css) {
  return Clean(css, nullptr);
}

bool HasBlockedCss(std::string_view css) {
  bool blocked = false;
  Clean(css, &blocked);
  return blocked;
}

}  // namespace bro::boosts
