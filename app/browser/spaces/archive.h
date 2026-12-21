#ifndef BRO_BROWSER_SPACES_ARCHIVE_H_
#define BRO_BROWSER_SPACES_ARCHIVE_H_

#include <array>
#include <string>
#include <vector>

#include "base/time/time.h"

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::spaces {

// Today's tabs closed for being unused (like Arc): list of {url, title,
// space, archived} dictionaries, most recent first, kept kArchiveKeep.
inline constexpr char kArchivePref[] = "bro.archived_tabs";
// Hours without use before a today tab is archived; 0: never.
inline constexpr char kArchiveAfterHoursPref[] = "bro.archive_after_hours";
inline constexpr int kDefaultArchiveAfterHours = 12;
// The delays offered in the interface (Arc's, plus never).
inline constexpr std::array<int, 5> kArchiveAfterChoices = {12, 24, 7 * 24,
                                                         30 * 24, 0};
inline constexpr base::TimeDelta kArchiveKeep = base::Days(30);
inline constexpr size_t kArchiveMaxEntries = 500;

// "12 heures", "7 jours", "jamais"...
std::u16string ArchiveAfterLabel(int hours);

struct ArchivedTab {
  std::string url;
  std::string title;
  std::string space_id;
  base::Time archived;
};

void RegisterArchivePrefs(user_prefs::PrefRegistrySyncable* registry);
std::vector<ArchivedTab> LoadArchive(PrefService* prefs);
// Adds `tabs` first; drops entries older than kArchiveKeep or beyond
// kArchiveMaxEntries.
void AddToArchive(PrefService* prefs, const std::vector<ArchivedTab>& tabs);
// Puts another browser's archived tabs in their place by date, under the same
// limits as AddToArchive; a tab already there (its URL, archived in the same
// second) is not added again, and counts in `already`. How many came in.
size_t MergeIntoArchive(PrefService* prefs,
                        const std::vector<ArchivedTab>& tabs,
                        size_t* already);
// Removes the entry archived at `archived` with `url` (it was reopened).
void RemoveFromArchive(PrefService* prefs,
                       const std::string& url,
                       base::Time archived);
// Forgets every tab archived from Space `space_id`.
void ClearArchive(PrefService* prefs, const std::string& space_id);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_ARCHIVE_H_
