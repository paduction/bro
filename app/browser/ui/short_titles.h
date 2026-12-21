#ifndef BRO_BROWSER_UI_SHORT_TITLES_H_
#define BRO_BROWSER_UI_SHORT_TITLES_H_

#include <string>

#include "base/functional/callback_forward.h"

class GURL;
class Profile;

namespace bro {

// The sidebar's long titles in fewer words (spaces::kAiShortTitlesPref):
// "Amazon.fr : Casque audio Sony WH…" → "Casque Sony WH-1000XM6". First
// without the site's name (ai/title_cleaner.h); still too long, Apple's model
// picks words of the title: once per title, one at a time, and only for a
// title that stays a few seconds. Kept in memory, never written; nothing in
// private windows.
//
// What to show of `title` in `room` px: itself when it fits. `key` names the
// row (its tab, its pinned site). `ready` runs when a shorter one arrives.
std::u16string ShortTitleFor(Profile* profile,
                             const std::string& key,
                             const GURL& url,
                             const std::u16string& title,
                             int room,
                             base::OnceClosure ready);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SHORT_TITLES_H_
