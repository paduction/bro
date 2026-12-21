#ifndef BRO_BROWSER_UI_BRO_STRINGS_H_
#define BRO_BROWSER_UI_BRO_STRINGS_H_

#include <string>
#include <string_view>
#include <vector>

// Bro's own interface text, written in French in the code: in English when
// the browser's language (Chromium's, from the system or --lang) is not
// French, as the prototype's `lang` (docs/design/etape-2). Chromium's own text
// keeps its translations.
namespace bro {

bool IsFrench();

// `french` in the browser's language.
std::u16string Tr(std::u16string_view french);
// The same, then $1, $2… replaced by `values`.
std::u16string Tr(std::u16string_view french,
                  const std::vector<std::u16string>& values);
// A word whose translation depends on where it is used ("Lecture": play or
// reading): looked up as "context|word".
std::u16string TrIn(std::u16string_view context, std::u16string_view french);

}  // namespace bro

#endif  // BRO_BROWSER_UI_BRO_STRINGS_H_
