#ifndef BRO_BROWSER_SPACES_SPACE_PARTITIONS_H_
#define BRO_BROWSER_SPACES_SPACE_PARTITIONS_H_

#include <map>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"

class BrowserWindowInterface;

namespace base {
class FilePath;
}
class GURL;
class PrefService;

namespace content {
class BrowserContext;
class SiteInstance;
class StoragePartitionConfig;
class WebContents;
}  // namespace content

// Separate Spaces (like Firn's): the Spaces share the profile's cookies,
// sign-ins, site data and cache (as Arc's), unless one is separated
// ("Connexions séparées"): it then keeps its own in a storage partition of its
// own, which other Spaces can share ("Connexions partagées avec…"). A Space's
// `partition` names it: empty is the profile's own (also the favorites'). A tab's pages stay in the partition it was made
// in (Chromium's fixed storage partitions); a tab that changes Space is
// opened again in the new one. Dependency-light: Chromium's navigator and
// session restore call it.
namespace bro::spaces {

// The partitions' domain (Chromium: [a-z]+).
inline constexpr char kPartitionDomain[] = "brospace";

// `partition`'s config in `context` (the default one for "").
content::StoragePartitionConfig PartitionConfig(content::BrowserContext* context,
                                                const std::string& partition);
// The partition `contents` uses ("" for the profile's own).
std::string PartitionOf(content::WebContents* contents);
// A SiteInstance in a new BrowsingInstance of `partition` for `url`; null
// for "" (Chromium's own then applies).
scoped_refptr<content::SiteInstance> SiteInstanceFor(
    content::BrowserContext* context,
    const std::string& partition,
    const GURL& url);
// The partition of Space `space_id` (from the Spaces pref); "" when the
// Space shares the profile's, or is unknown.
std::string PartitionOfSpace(PrefService* prefs, const std::string& space_id);

// Session and tab restore: the SiteInstance for a restored tab, from its
// Bro data (its Space, or its favorite); null for the profile's partition.
scoped_refptr<content::SiteInstance> SiteInstanceForRestoredTab(
    content::BrowserContext* context,
    PrefService* prefs,
    const std::map<std::string, std::string>& tab_data,
    const GURL& url);

// New tabs of a Bro window go to the partition its provider gives (the
// shown Space's, or a favorite's while one opens).
using PartitionProvider = base::RepeatingCallback<std::string()>;
void SetNewTabPartitionProvider(BrowserWindowInterface* window,
                                PartitionProvider provider);
// Null for a window without provider, or the profile's own partition.
scoped_refptr<content::SiteInstance> SiteInstanceForNewTab(
    BrowserWindowInterface* window,
    content::BrowserContext* context,
    const GURL& url);

// A deleted Space's data: `partition`'s cookies, site data and caches,
// cleared now (its tabs have left it for another Space's)…
void ClearPartition(content::BrowserContext* context,
                    const std::string& partition);
// …and its directory, at the next start (before anything can load it):
// the directories of the Spaces' domain that none of `in_use` names are
// deleted, off the UI thread.
void RemoveUnusedPartitions(const base::FilePath& profile_path,
                            const std::vector<std::string>& in_use);
// The Spaces made to share the profile's sign-ins (kSignInsSharedPref): the
// cookies of `partitions` join the profile's, the most recently used of the
// same cookie winning (a site signed in several Spaces keeps the last
// account used); then they are written to disk and `done` runs.
void MergeSignIns(content::BrowserContext* context,
                  const std::vector<std::string>& partitions,
                  base::OnceClosure done);
// Where Chromium keeps `partition` in the profile: Storage/ext/brospace/ and
// the first 6 bytes of the SHA-256 of its name, in hexadecimal.
base::FilePath PartitionDirectory(const base::FilePath& profile_path,
                                  const std::string& partition);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_SPACE_PARTITIONS_H_
