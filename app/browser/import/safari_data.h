#ifndef BRO_BROWSER_IMPORT_SAFARI_DATA_H_
#define BRO_BROWSER_IMPORT_SAFARI_DATA_H_

#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "bro/browser/import/imported_data.h"
#include "bro/browser/import/mozilla_data.h"

namespace bro::importer {

// Safari's history, from its folder (~/Library/Safari): kDenied unless Bro
// has Full Disk Access. The visits since `since`, the most recent first.
// Blocking.
ImportedHistory ReadSafariHistory(const base::FilePath& folder,
                                  base::Time since);

// What a file exported by a browser holds: Safari's archive (File › Export
// Browsing Data to File…, a .zip or the folder it opens into), or one of its
// files alone; a .csv of passwords or an .html of bookmarks from any
// browser. The texts stay in memory: the passwords in them are never written
// elsewhere, and are wiped with this object.
struct ExportedFiles {
  ExportedFiles();
  ExportedFiles(ExportedFiles&&);
  ExportedFiles& operator=(ExportedFiles&&);
  ~ExportedFiles();

  ReadStatus status = ReadStatus::kMissing;
  std::string bookmarks_html;
  std::string history_json;
  std::string passwords_csv;
};
// Blocking.
ExportedFiles ReadExportedFiles(const base::FilePath& path);

// Bookmarks in the format every browser exports (Netscape's).
ImportedBookmarks ParseBookmarksHtml(std::string_view html);

// Safari's exported history.
ImportedHistory ParseSafariHistoryJson(std::string_view json,
                                       base::Time since);

// Passwords exported by a browser or a password manager.
ImportedLogins ParsePasswordsCsv(std::string_view csv);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_SAFARI_DATA_H_
