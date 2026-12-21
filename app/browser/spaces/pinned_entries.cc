#include "bro/browser/spaces/pinned_entries.h"

#include <algorithm>

#include "base/uuid.h"

namespace bro::spaces {

PinnedEntry::PinnedEntry() = default;
PinnedEntry::PinnedEntry(const PinnedEntry&) = default;
PinnedEntry& PinnedEntry::operator=(const PinnedEntry&) = default;
PinnedEntry::PinnedEntry(PinnedEntry&&) = default;
PinnedEntry& PinnedEntry::operator=(PinnedEntry&&) = default;
PinnedEntry::~PinnedEntry() = default;

// static
PinnedEntry PinnedEntry::Site(std::string title, std::string url) {
  PinnedEntry entry;
  entry.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  entry.title = std::move(title);
  entry.url = std::move(url);
  return entry;
}

// static
PinnedEntry PinnedEntry::Folder(std::string title) {
  PinnedEntry entry;
  entry.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  entry.title = std::move(title);
  entry.folder = true;
  return entry;
}

base::ListValue PinnedTreeToValue(const PinnedTree& tree) {
  base::ListValue list;
  for (const PinnedEntry& entry : tree) {
    base::DictValue dict;
    dict.Set("id", entry.id);
    dict.Set("title", entry.title);
    if (entry.folder) {
      dict.Set("folder", true);
      dict.Set("expanded", entry.expanded);
      dict.Set("children", PinnedTreeToValue(entry.children));
      if (entry.hue) {
        dict.Set("hue", *entry.hue);
      }
    } else {
      dict.Set("url", entry.url);
      if (entry.renamed) {
        dict.Set("renamed", true);
      }
    }
    list.Append(std::move(dict));
  }
  return list;
}

PinnedTree PinnedTreeFromValue(const base::ListValue* list) {
  PinnedTree tree;
  if (!list) {
    return tree;
  }
  for (const base::Value& item : *list) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* title = dict ? dict->FindString("title") : nullptr;
    if (!id || !title) {
      continue;
    }
    PinnedEntry entry;
    entry.id = *id;
    entry.title = *title;
    entry.folder = dict->FindBool("folder").value_or(false);
    if (entry.folder) {
      entry.expanded = dict->FindBool("expanded").value_or(true);
      entry.children = PinnedTreeFromValue(dict->FindList("children"));
      entry.hue = dict->FindInt("hue");
    } else if (const std::string* url = dict->FindString("url")) {
      entry.url = *url;
      entry.renamed = dict->FindBool("renamed").value_or(false);
    }
    tree.push_back(std::move(entry));
  }
  return tree;
}

PinnedEntry* FindEntry(PinnedTree& tree, const std::string& id) {
  for (PinnedEntry& entry : tree) {
    if (entry.id == id) {
      return &entry;
    }
    if (PinnedEntry* child = FindEntry(entry.children, id)) {
      return child;
    }
  }
  return nullptr;
}

const PinnedEntry* FindEntry(const PinnedTree& tree, const std::string& id) {
  return FindEntry(const_cast<PinnedTree&>(tree), id);
}

std::optional<PinnedEntry> TakeEntry(PinnedTree& tree, const std::string& id) {
  for (auto it = tree.begin(); it != tree.end(); ++it) {
    if (it->id == id) {
      PinnedEntry entry = std::move(*it);
      tree.erase(it);
      return entry;
    }
    if (std::optional<PinnedEntry> child = TakeEntry(it->children, id)) {
      return child;
    }
  }
  return std::nullopt;
}

int DepthOf(const PinnedTree& tree, const std::string& id) {
  for (const PinnedEntry& entry : tree) {
    if (entry.id == id) {
      return 0;
    }
    if (const int depth = DepthOf(entry.children, id); depth >= 0) {
      return depth + 1;
    }
  }
  return -1;
}

int FolderLevels(const PinnedEntry& entry) {
  if (!entry.is_folder()) {
    return 0;
  }
  int levels = 0;
  for (const PinnedEntry& child : entry.children) {
    levels = std::max(levels, FolderLevels(child));
  }
  return levels + 1;
}

void AddEntry(PinnedTree& tree, PinnedEntry entry,
              const std::string& folder_id) {
  PinnedEntry* folder = folder_id.empty() ? nullptr : FindEntry(tree, folder_id);
  if (folder && folder->is_folder() &&
      DepthOf(tree, folder_id) + 1 + FolderLevels(entry) <= kMaxFolderDepth) {
    folder->children.push_back(std::move(entry));
  } else {
    tree.push_back(std::move(entry));
  }
}

namespace {

// Inserts into the list (at `depth`) that holds the anchor, searching
// nested folders; `top` is the root-level ancestor of that list's entries.
bool InsertNear(PinnedTree& root,
                PinnedTree& list,
                int depth,
                PinnedTree::iterator top,
                PinnedEntry& entry,
                const std::string& anchor_id,
                bool after) {
  for (auto it = list.begin(); it != list.end(); ++it) {
    const PinnedTree::iterator ancestor = depth == 0 ? it : top;
    if (it->id == anchor_id) {
      if (depth + FolderLevels(entry) > kMaxFolderDepth) {
        // Too deep here: next to the top-level ancestor instead.
        root.insert(after ? ancestor + 1 : ancestor, std::move(entry));
      } else {
        list.insert(after ? it + 1 : it, std::move(entry));
      }
      return true;
    }
    if (InsertNear(root, it->children, depth + 1, ancestor, entry, anchor_id,
                   after)) {
      return true;
    }
  }
  return false;
}

}  // namespace

void InsertEntry(PinnedTree& tree,
                 PinnedEntry entry,
                 const std::string& anchor_id,
                 bool after) {
  if (!InsertNear(tree, tree, 0, tree.begin(), entry, anchor_id, after)) {
    tree.push_back(std::move(entry));
  }
}

bool DissolveFolder(PinnedTree& tree, const std::string& id) {
  for (auto it = tree.begin(); it != tree.end(); ++it) {
    if (it->id == id) {
      if (!it->is_folder()) {
        return false;
      }
      PinnedTree children = std::move(it->children);
      it = tree.erase(it);
      tree.insert(it, std::make_move_iterator(children.begin()),
                  std::make_move_iterator(children.end()));
      return true;
    }
    if (DissolveFolder(it->children, id)) {
      return true;
    }
  }
  return false;
}

std::vector<const PinnedEntry*> Folders(const PinnedTree& tree) {
  std::vector<const PinnedEntry*> folders;
  for (const PinnedEntry& entry : tree) {
    if (entry.is_folder()) {
      folders.push_back(&entry);
      std::vector<const PinnedEntry*> nested = Folders(entry.children);
      folders.insert(folders.end(), nested.begin(), nested.end());
    }
  }
  return folders;
}

}  // namespace bro::spaces
