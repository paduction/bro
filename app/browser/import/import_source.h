#ifndef BRO_BROWSER_IMPORT_IMPORT_SOURCE_H_
#define BRO_BROWSER_IMPORT_IMPORT_SOURCE_H_

#include <stddef.h>

#include <map>
#include <string>
#include <vector>

#include "base/files/file_path.h"

namespace bro::importer {

// What can come from another browser, in the order it is imported.
enum class DataType {
  kSpaces,     // Arc, Zen: the Spaces, their pinned sites and favorites.
  kBookmarks,  // In a folder of the Space shown.
  kArchive,    // Arc's archived tabs.
  kHistory,
  kPasswords,
  kCookies,     // The sites' sign-ins.
  kExtensions,  // A list: each is installed from the Chrome Web Store.
  kSearchEngines,  // The shortcuts to search a site from the address field.
};

enum class SourceKind { kArc, kChromium, kFirefox, kZen, kSafari, kFile };

// A browser on this Mac (one of its profiles, for Chrome's family), or a file
// exported by one.
struct ImportSource {
  SourceKind kind = SourceKind::kChromium;
  // "Chrome", or "Chrome (Travail)" when it has several profiles; a file's
  // name.
  std::string name;
  // Arc: every profile its Spaces use. The others: one. A file: its path.
  std::vector<base::FilePath> profiles;
  // Arc, when it has several: their names. Each has its own sign-ins, perhaps
  // to the same sites, and Bro's Spaces share theirs: those of one profile
  // come in, the first Space's unless the user picks another.
  std::vector<std::string> profile_names;
  size_t cookies_profile = 0;
  // The keychain item whose secret encrypts its passwords and cookies
  // ("Chrome Safe Storage"); empty for the others.
  std::string keychain_service;
  std::string keychain_account;
};

// What Bro imports from `source`.
std::vector<DataType> TypesOf(const ImportSource& source);

// The browsers on this Mac with something to import. Blocking.
std::vector<ImportSource> DetectImportSources();

// Chrome's family: the profiles in `user_data` with their names ("" when
// there is only one), the last used first. Blocking.
struct ProfileFolder {
  std::string name;
  base::FilePath path;
};
std::vector<ProfileFolder> ChromiumProfiles(
    const base::FilePath& user_data);

// Arc's profiles, their name by their folder ("Profile 1"). Blocking.
std::map<std::string, std::string> ArcProfileNames();

// Firefox's (or Zen's): the profiles in `root` with something in them and
// their names ("" when there is only one), the default first. Blocking.
std::vector<ProfileFolder> MozillaProfiles(const base::FilePath& root);
// The same, only what profiles.ini says: the folders (relative to its own, or
// absolute) in order of preference, with their names.
struct MozillaIni {
  struct Entry {
    std::string name;
    std::string path;
  };
  std::vector<Entry> profiles;
  // The databases where Firefox 138 and later list the profiles made with
  // their new menu, which are not in profiles.ini.
  std::vector<std::string> groups;
};
MozillaIni ParseMozillaIni(const std::string& ini);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_IMPORT_SOURCE_H_
