#ifndef BRO_BROWSER_SPACES_ARC_IMPORT_H_
#define BRO_BROWSER_SPACES_ARC_IMPORT_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/spaces_prefs.h"

namespace bro::spaces {

// What Bro takes from Arc ("Coming from Arc?"): its Spaces with their
// pinned tabs and folders, and its favorites (Arc's "top apps", one grid per
// Arc profile). Not its today tabs; its archive, history and passwords are
// read apart (bro/browser/import). Zen's Spaces come in this form too
// (bro/browser/import/zen_import.h).
struct ArcImport {
  // In Arc's order, each with a new id, the design system hue nearest to
  // its theme's, and no icon (Arc's are emoji).
  std::vector<Space> spaces;
  // Their ids in Arc, in the order of `spaces` (its archive names them).
  std::vector<std::string> source_ids;
  // The folder of each one's Arc profile ("Default", "Profile 1"), in the
  // order of `spaces`; empty when Arc says it in a way Bro does not know.
  std::vector<std::string> profile_folders;
  // The shared favorites: the default profile's top apps.
  std::vector<Favorite> favorites;
  // Each Space's own (Space::own_favorites): its profile's top apps, with
  // new ids. In the order of `spaces`.
  std::vector<std::vector<Favorite>> space_favorites;
};

// Arc's sidebar: ~/Library/Application Support/Arc/StorableSidebar.json.
base::FilePath ArcSidebarPath();

// Reads Arc's sidebar file (its "sidebar" → "containers" model: "spaces"
// and "items" as alternating id / object lists). Nullopt when it is not
// that, or holds no Space.
std::optional<ArcImport> ParseArcSidebar(std::string_view json);

// The hue (OKLCH, degrees) of an sRGB color, components in [0, 1].
int OklchHue(double red, double green, double blue);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_ARC_IMPORT_H_
