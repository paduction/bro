#include "bro/browser/ai/instant_link.h"

#include "base/containers/fixed_flat_set.h"
#include "base/strings/escape.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace bro::ai {

std::u16string InstantLinkQuery(std::u16string_view text) {
  text = base::TrimWhitespace(text, base::TRIM_ALL);
  // The longest first.
  static constexpr std::u16string_view kOpening[] = {
      u"ouvre-moi ", u"ouvre moi ", u"emmène-moi sur ", u"va sur ",
      u"ouvre ",     u"ouvrir ",    u"take me to ",      u"go to ",
      u"open ",
  };
  // "open source", "open air": words of a search.
  static constexpr auto kNotOpened = base::MakeFixedFlatSet<std::u16string_view>({
      u"access", u"ai", u"air", u"bar", u"data", u"office", u"source",
      u"space",
  });
  for (std::u16string_view word : kOpening) {
    if (!base::StartsWith(text, word, base::CompareCase::INSENSITIVE_ASCII)) {
      continue;
    }
    const std::u16string query(
        base::TrimWhitespace(text.substr(word.size()), base::TRIM_ALL));
    const std::u16string first = base::ToLowerASCII(
        std::u16string_view(query).substr(0, query.find(u' ')));
    return query.size() < 2 || (word == u"open " && kNotOpened.contains(first))
               ? std::u16string()
               : query;
  }
  return std::u16string();
}

GURL InstantLinkUrl(std::u16string_view query) {
  return GURL("https://duckduckgo.com/?q=" +
              base::EscapeQueryParamValue("\\" + base::UTF16ToUTF8(query),
                                          /*use_plus=*/false));
}

}  // namespace bro::ai
