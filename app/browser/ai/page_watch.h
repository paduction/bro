#ifndef BRO_BROWSER_AI_PAGE_WATCH_H_
#define BRO_BROWSER_AI_PAGE_WATCH_H_

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "url/gurl.h"

// "Me prévenir si la page change" (ui/page_watcher.h): the pages watched, as
// saved, and what changed in one. Pure, for the unit tests.
namespace bro::ai {

struct PageText;

inline constexpr size_t kMaxPageWatches = 20;
// How often a page is looked at, in hours.
inline constexpr std::array<int, 3> kWatchEveryChoices = {1, 6, 24};

struct PageWatch {
  enum class State {
    kOk,
    // The last look failed (no network, an error of the site, a page without
    // text): tried again an hour later.
    kUnreachable,
    // The page asks to sign in now: stopped, until the user resumes it.
    kSignIn,
  };

  PageWatch();
  PageWatch(const PageWatch&);
  PageWatch(PageWatch&&);
  PageWatch& operator=(const PageWatch&);
  PageWatch& operator=(PageWatch&&);
  ~PageWatch();

  std::string id;
  GURL url;
  std::u16string title;
  // "le prix"; empty: all the text.
  std::u16string interest;
  int every_hours = 6;
  bool paused = false;
  State state = State::kOk;
  base::Time last_look;
  base::Time last_change;
  // What changed then, in a sentence.
  std::u16string last_news;
};

// The saved list: entries without an id or a web address are dropped, so are
// those past kMaxPageWatches; a wrong frequency becomes 6 hours.
std::vector<PageWatch> ReadPageWatches(const base::ListValue& list);
base::ListValue WritePageWatches(const std::vector<PageWatch>& watches);

// Whether the page is still looked at.
bool IsActive(const PageWatch& watch);
// When `watch` is to be looked at; a last look in the future (the clock was
// set back) counts as `now`.
base::Time NextLook(const PageWatch& watch, base::Time now);
// The active page to look at first, if any.
const PageWatch* NextWatch(const std::vector<PageWatch>& watches,
                           base::Time now);

// Why a page read without the user's cookies cannot be watched, if so.
enum class Watchable { kYes, kSignIn, kNoText };
// `asked`: the address watched; `final`: where it led; `status`: HTTP's.
Watchable WatchableFrom(const GURL& asked,
                        const GURL& final,
                        int status,
                        const PageText& page);

// The lines that came and went, in their order, one per line; moved ones are
// no change, nor are those that only tell the time ("il y a 3 minutes",
// "12:04", "1 234 vues").
struct TextChange {
  std::string before;
  std::string after;
  bool empty() const { return before.empty() && after.empty(); }
};
TextChange CompareTexts(std::string_view before, std::string_view after);

// Without Apple's model: whether the change has to do with `interest`, by its
// words ("prix" and "price" also look for an amount). Always, when empty.
bool MatchesInterest(const TextChange& change, std::u16string_view interest);

}  // namespace bro::ai

#endif  // BRO_BROWSER_AI_PAGE_WATCH_H_
