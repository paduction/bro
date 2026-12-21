#ifndef BRO_BROWSER_UI_SEARCH_SHORTCUT_H_
#define BRO_BROWSER_UI_SEARCH_SHORTCUT_H_

#include <optional>
#include <string>
#include <string_view>

#include "url/gurl.h"

class Profile;

namespace bro {

// "w chats" in the command bar: a search with the engine whose shortcut is
// "w", one the user made (in Chromium's settings) or brought from another
// browser ("Importer").
struct ShortcutSearch {
  std::u16string engine;  // "Wikipédia".
  std::u16string terms;   // "chats".
  GURL url;
};

// nullopt when `typed` does not start with one of them and a word.
std::optional<ShortcutSearch> FindShortcutSearch(Profile* profile,
                                                 std::u16string_view typed);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SEARCH_SHORTCUT_H_
