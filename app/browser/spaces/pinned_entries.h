#ifndef BRO_BROWSER_SPACES_PINNED_ENTRIES_H_
#define BRO_BROWSER_SPACES_PINNED_ENTRIES_H_

#include <optional>
#include <string>
#include <vector>

#include "base/values.h"

namespace bro::spaces {

// A Space's pinned site, or a folder of them (folders nest up to
// kMaxFolderDepth levels, the mockup's "Nouveau sous-dossier"). Pinned sites
// stay in the sidebar, greyed out, when not open.
struct PinnedEntry {
  PinnedEntry();
  PinnedEntry(const PinnedEntry&);
  PinnedEntry& operator=(const PinnedEntry&);
  PinnedEntry(PinnedEntry&&);
  PinnedEntry& operator=(PinnedEntry&&);
  ~PinnedEntry();

  static PinnedEntry Site(std::string title, std::string url);
  static PinnedEntry Folder(std::string title);

  bool is_folder() const { return folder; }

  std::string id;
  std::string title;
  std::string url;  // Sites only.
  bool folder = false;
  bool expanded = true;  // Folders only.
  // Folders: a Space hue for the folder icon; none: neutral.
  std::optional<int> hue;
  // Sites: named by the user, the name replaces the page's title.
  bool renamed = false;
  std::vector<PinnedEntry> children;  // Folders only.
};

using PinnedTree = std::vector<PinnedEntry>;

// Folders inside folders: at most this many levels.
inline constexpr int kMaxFolderDepth = 3;

base::ListValue PinnedTreeToValue(const PinnedTree& tree);
PinnedTree PinnedTreeFromValue(const base::ListValue* list);

// Lookups and edits on a tree. Ids are unique within a profile.
PinnedEntry* FindEntry(PinnedTree& tree, const std::string& id);
const PinnedEntry* FindEntry(const PinnedTree& tree, const std::string& id);
// Removes and returns the entry (a folder comes with its children).
std::optional<PinnedEntry> TakeEntry(PinnedTree& tree, const std::string& id);
// How deep `id` is (0: at the root), or -1 when absent.
int DepthOf(const PinnedTree& tree, const std::string& id);
// Levels of folders in `entry`, itself included (0 for a site).
int FolderLevels(const PinnedEntry& entry);
// Adds `entry` at the end of `folder_id`'s children, or of the root when
// `folder_id` is empty, not a folder, or would nest folders too deep.
void AddEntry(PinnedTree& tree, PinnedEntry entry,
              const std::string& folder_id);
// Adds `entry` just before `anchor_id` (or after it, with `after`), in the
// list that holds the anchor (a folder that would nest too deep goes next to
// the anchor's top-level ancestor). Without such an anchor, adds it at the
// root's end.
void InsertEntry(PinnedTree& tree,
                 PinnedEntry entry,
                 const std::string& anchor_id,
                 bool after);
// Replaces folder `id` by its children, in place. False if not a folder.
bool DissolveFolder(PinnedTree& tree, const std::string& id);
// All folders, nested ones included, in display order.
std::vector<const PinnedEntry*> Folders(const PinnedTree& tree);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_PINNED_ENTRIES_H_
