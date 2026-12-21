#ifndef BRO_BROWSER_IMPORT_MOZILLA_DATA_H_
#define BRO_BROWSER_IMPORT_MOZILLA_DATA_H_

#include "base/files/file_path.h"
#include "bro/browser/import/imported_data.h"
#include "bro/browser/spaces/pinned_entries.h"

// A profile of Firefox or Zen, read for "Importer". Blocking; nothing is
// written.
namespace bro::importer {

// The visits since `since`, the most recent first.
ImportedHistory ReadMozillaHistory(const base::FilePath& profile,
                                   base::Time since);

// The bookmarks: the toolbar's at the top, the other lists in a folder.
struct ImportedBookmarks {
  ImportedBookmarks();
  ImportedBookmarks(ImportedBookmarks&&);
  ImportedBookmarks& operator=(ImportedBookmarks&&);
  ~ImportedBookmarks();

  ReadStatus status = ReadStatus::kMissing;
  spaces::PinnedTree tree;
};
ImportedBookmarks ReadMozillaBookmarks(const base::FilePath& profile);

// The saved passwords (logins.json, with nss_keys.h): kLocked when the user
// chose a primary password.
ImportedLogins ReadMozillaLogins(const base::FilePath& profile);

// The cookies still valid (cookies.sqlite, which is not encrypted), but the
// ones sites keep inside other sites and the containers'. Firefox does not
// keep there those that end with the session.
ImportedCookies ReadMozillaCookies(const base::FilePath& profile);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_MOZILLA_DATA_H_
