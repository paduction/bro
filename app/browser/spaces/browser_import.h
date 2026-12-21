#ifndef BRO_BROWSER_SPACES_BROWSER_IMPORT_H_
#define BRO_BROWSER_SPACES_BROWSER_IMPORT_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "build/build_config.h"
#include "url/gurl.h"

namespace bro::spaces {

// The other browsers' bookmarks ("Importer les favoris"): Chromium's family
// (Chrome, Brave, Dia, Edge…) from its profile's Bookmarks file, Safari from
// its Bookmarks.plist (which macOS only opens with Full Disk Access). Their
// icons come along, from the browser's Favicons database: Bro shows them
// before the pages are ever loaded. The browsers themselves are found by
// bro/browser/import/import_source.h.
struct BrowserSource {
  std::string name;  // "Chrome": also the folder the bookmarks go into.
  // The profile's folder (its Bookmarks and Favicons), or Safari's.
  base::FilePath profile;
  bool safari = false;
};

// A page's icon as another browser stored it (PNG).
struct SiteIcon {
  GURL page_url;
  GURL icon_url;
  std::string png;
};

struct BookmarksImport {
  // The bookmarks bar's, then a folder for each other list ("Autres
  // favoris"), folders at most kMaxFolderDepth - 1 deep (they go into the
  // browser's folder).
  PinnedTree tree;
  std::vector<SiteIcon> icons;
  // Safari's bookmarks, without Full Disk Access.
  bool denied = false;
};

// Reads `source`'s bookmarks and their icons. Blocking.
BookmarksImport ReadBookmarks(const BrowserSource& source);

// A Chromium "Bookmarks" file; nullopt when it is not one.
std::optional<PinnedTree> ParseChromiumBookmarks(std::string_view json);

// Folders deeper than `levels` (1: no folder in folders) give their sites,
// in order, to the deepest folder kept above them.
void LimitFolderDepth(PinnedTree& tree, int levels);

// The sites' URLs, in order.
std::vector<GURL> SiteUrls(const PinnedTree& tree);

// The icons of `pages` in a Chromium "Favicons" database (read from a copy:
// the browser may be holding it): the page's own, else one of its site's.
// Blocking.
std::vector<SiteIcon> ReadChromiumIcons(const base::FilePath& favicons,
                                        const std::vector<GURL>& pages);

// A Chromium-family browser's profile in `user_data` (its last used, else
// "Default"); empty when it has none.
base::FilePath ChromiumProfile(const base::FilePath& user_data);

#if BUILDFLAG(IS_MAC)
// Safari's bookmarks bar, then its menu as a folder. `denied`: macOS refused
// to open the file.
std::optional<PinnedTree> ReadSafariBookmarks(const base::FilePath& plist,
                                              bool* denied);
// System Settings › Privacy & Security › Full Disk Access.
void OpenFullDiskAccessSettings();
#endif

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_BROWSER_IMPORT_H_
