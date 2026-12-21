#ifndef BRO_BROWSER_AI_INSTANT_LINK_H_
#define BRO_BROWSER_AI_INSTANT_LINK_H_

#include <string>
#include <string_view>

class GURL;

// "ouvre la fiche Wikipédia de Lisbonne" (the command bar): straight to the
// first result rather than to a page of results. Pure, for the unit tests.
namespace bro::ai {

// What follows a word that asks to open ("ouvre", "va sur", "open", "go to"),
// or empty when `text` does not start with one.
std::u16string InstantLinkQuery(std::u16string_view text);

// DuckDuckGo's own way there: a search starting with "\" leads to its first
// result (duckduckgo.com/bangs). Nothing is read from a page of results.
GURL InstantLinkUrl(std::u16string_view query);

}  // namespace bro::ai

#endif  // BRO_BROWSER_AI_INSTANT_LINK_H_
