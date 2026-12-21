#ifndef BRO_BROWSER_AI_TITLE_CLEANER_H_
#define BRO_BROWSER_AI_TITLE_CLEANER_H_

#include <string>
#include <string_view>
#include <utility>

class GURL;

// Shorter titles for the sidebar's rows (ui/short_titles.h). Pure, for the
// unit tests.
namespace bro::ai {

// "(3) Messages" → {"(3) ", "Messages"}: the count changes, the title under
// it does not.
std::pair<std::u16string_view, std::u16string_view> SplitTitleCount(
    std::u16string_view title);

// `title` without the site's name at its start or its end, which its icon
// already says: "Amazon.fr : Casque audio" → "Casque audio", "Lisbonne —
// Wikipédia" (on wikipedia.org) → "Lisbonne". The title itself when there is
// nothing to take out, or nothing else in it.
std::u16string RemoveSiteName(std::u16string_view title, const GURL& url);

// "Les chats domestiques : histoire, caractère et soins" → "Les chats
// domestiques": what stands before the first separator, when its three words
// or more make a title; empty otherwise ("Show HN: …").
std::u16string_view FirstPart(std::u16string_view title);

// Whether the model may be asked to shorten it: several words, not an
// address.
bool CanShortenTitle(std::u16string_view title);

// What the model answered, if it can stand for `title`: one line, shorter,
// made of the title's own words only (a page cannot have another name shown,
// nor the model make one up); empty otherwise.
std::u16string CheckedShortTitle(std::u16string_view answer,
                                 std::u16string_view title);

}  // namespace bro::ai

#endif  // BRO_BROWSER_AI_TITLE_CLEANER_H_
