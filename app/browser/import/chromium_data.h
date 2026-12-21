#ifndef BRO_BROWSER_IMPORT_CHROMIUM_DATA_H_
#define BRO_BROWSER_IMPORT_CHROMIUM_DATA_H_

#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "bro/browser/import/imported_data.h"

// A profile of Chrome's family (Arc's too), read for "Importer". Blocking;
// nothing is written. A damaged or unknown file gives kUnreadable.
namespace bro::importer {

class SafeStorageKey;

// The visits since `since`, the most recent first.
ImportedHistory ReadChromiumHistory(const base::FilePath& profile,
                                    base::Time since);

// The saved passwords (not the sites where saving was refused).
ImportedLogins ReadChromiumLogins(const base::FilePath& profile,
                                  const SafeStorageKey& key);

// The cookies still valid, but the ones sites keep inside other sites
// (CookiePartitionKey).
ImportedCookies ReadChromiumCookies(const base::FilePath& profile,
                                    const SafeStorageKey& key);

// The search shortcuts the user made or turned on.
ImportedSearchEngines ReadChromiumSearchEngines(const base::FilePath& profile);

// The extensions installed from the Chrome Web Store, by name.
struct ImportableExtension {
  std::string id;
  std::string name;
};
std::vector<ImportableExtension> ReadChromiumExtensions(
    const base::FilePath& profile);
// Its page in the Chrome Web Store, where it is installed.
std::string WebStoreUrl(const std::string& extension_id);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_CHROMIUM_DATA_H_
