#include "bro/browser/import/zen_import.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/import/moz_lz4.h"
#include "bro/browser/spaces/browser_import.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_strings.h"
#include "sql/statement.h"
#include "url/gurl.h"

namespace bro::importer {

namespace {

constexpr size_t kMaxFileSize = 128 * 1024 * 1024;
constexpr size_t kMaxTabs = 5000;

// Firefox's session keeps what an extension of it set as text.
bool Flag(const base::DictValue& dict, std::string_view key) {
  const base::Value* value = dict.Find(key);
  if (!value) {
    return false;
  }
  if (value->is_bool()) {
    return value->GetBool();
  }
  return value->is_string() && value->GetString() == "true";
}

std::string Text(const base::DictValue& dict, std::string_view key) {
  const std::string* text = dict.FindString(key);
  return text ? *text : std::string();
}

struct Page {
  std::string url;
  std::string title;
  bool renamed = false;
};

// The page a pinned tab goes back to: the one it was pinned on, else the one
// it shows.
std::optional<Page> PageOf(const base::DictValue& tab) {
  const base::DictValue* entry =
      tab.FindDictByDottedPath("_zenPinnedInitialState.entry");
  if (!entry || Text(*entry, "url").empty()) {
    const base::ListValue* entries = tab.FindList("entries");
    if (!entries || entries->empty()) {
      return std::nullopt;
    }
    const int index = std::clamp(
        tab.FindInt("index").value_or(static_cast<int>(entries->size())), 1,
        static_cast<int>(entries->size()));
    entry = (*entries)[index - 1].GetIfDict();
  }
  if (!entry) {
    return std::nullopt;
  }
  const GURL url(Text(*entry, "url"));
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  Page page;
  page.url = url.spec();
  page.title = Text(tab, "zenStaticLabel");
  page.renamed = !page.title.empty();
  if (page.title.empty()) {
    page.title = Text(*entry, "title");
  }
  if (page.title.empty()) {
    page.title = url.host();
  }
  return page;
}

// A Space's color: its gradient's first one.
std::optional<int> HueOf(const base::DictValue& space) {
  const base::ListValue* colors =
      space.FindListByDottedPath("theme.gradientColors");
  if (!colors) {
    return std::nullopt;
  }
  for (const base::Value& color : *colors) {
    const base::DictValue* dict = color.GetIfDict();
    const base::ListValue* rgb = dict ? dict->FindList("c") : nullptr;
    if (rgb && rgb->size() >= 3 &&
        std::ranges::all_of(*rgb, [](const base::Value& c) {
          return c.is_int() || c.is_double();
        })) {
      return spaces::NearestSpaceHue(spaces::OklchHue(
          (*rgb)[0].GetDouble() / 255, (*rgb)[1].GetDouble() / 255,
          (*rgb)[2].GetDouble() / 255));
    }
  }
  return std::nullopt;
}

// Where a session keeps its Spaces: at its root, or in its first window that
// has some.
const base::DictValue* SpacesHolder(const base::DictValue& root) {
  if (const base::ListValue* list = root.FindList("spaces");
      list && !list->empty()) {
    return &root;
  }
  if (const base::ListValue* windows = root.FindList("windows")) {
    for (const base::Value& window : *windows) {
      const base::DictValue* dict = window.GetIfDict();
      const base::ListValue* list = dict ? dict->FindList("spaces") : nullptr;
      if (list && !list->empty()) {
        return dict;
      }
    }
  }
  return nullptr;
}

// Zen's folders, by id.
struct Folder {
  std::string name;
  std::string parent;
  // Tabs side by side: no folder in Bro, its tabs go to its parent.
  bool split = false;
};

// The folder (by id) `tab` goes in, with the ones around it, outermost
// first.
std::vector<std::string> FolderPath(const std::map<std::string, Folder>& all,
                                    std::string id) {
  std::vector<std::string> path;
  std::set<std::string> seen;
  while (!id.empty() && seen.insert(id).second) {
    auto it = all.find(id);
    if (it == all.end()) {
      break;
    }
    if (!it->second.split) {
      path.insert(path.begin(), id);
    }
    id = it->second.parent;
  }
  return path;
}

// The Spaces of a session: `holder` has its "spaces", "folders" and "tabs".
std::optional<spaces::ArcImport> SpacesOf(const base::DictValue& holder) {
  struct Workspace {
    raw_ptr<const base::DictValue> dict;
    double position;
  };
  std::vector<Workspace> workspaces;
  for (const base::Value& value : *holder.FindList("spaces")) {
    const base::DictValue* dict = value.GetIfDict();
    if (dict && !Text(*dict, "uuid").empty()) {
      workspaces.push_back({dict, dict->FindDouble("position").value_or(0)});
    }
  }
  // Already in order when they have no position.
  std::ranges::stable_sort(workspaces, {}, &Workspace::position);

  spaces::ArcImport result;
  std::map<std::string, size_t> space_index;
  for (const Workspace& workspace : workspaces) {
    const std::string uuid = Text(*workspace.dict, "uuid");
    if (!space_index.emplace(uuid, result.spaces.size()).second) {
      continue;
    }
    spaces::Space space;
    space.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    space.name = Text(*workspace.dict, "name");
    if (space.name.empty()) {
      space.name = "Zen " + base::NumberToString(result.spaces.size() + 1);
    }
    space.hue = HueOf(*workspace.dict)
                    .value_or(spaces::kSpaceHues[result.spaces.size() %
                                                 spaces::kSpaceHues.size()]);
    result.source_ids.push_back(uuid);
    result.spaces.push_back(std::move(space));
  }
  if (result.spaces.empty()) {
    return std::nullopt;
  }

  std::map<std::string, Folder> folders;
  if (const base::ListValue* list = holder.FindList("folders")) {
    for (const base::Value& value : *list) {
      const base::DictValue* dict = value.GetIfDict();
      if (dict && !Text(*dict, "id").empty()) {
        folders[Text(*dict, "id")] = {Text(*dict, "name"),
                                      Text(*dict, "parentId"),
                                      Flag(*dict, "splitViewGroup")};
      }
    }
  }

  const base::ListValue* tabs = holder.FindList("tabs");
  size_t budget = kMaxTabs;
  // A folder made in a Space: where it is, by its id in Zen.
  std::map<std::pair<size_t, std::string>, std::string> made;
  for (size_t t = 0; tabs && t < tabs->size() && budget > 0; ++t) {
    const base::DictValue* tab = (*tabs)[t].GetIfDict();
    if (!tab || Flag(*tab, "zenIsEmpty") || Flag(*tab, "zenIsGlance")) {
      continue;
    }
    const bool essential = Flag(*tab, "zenEssential");
    if (!essential && !Flag(*tab, "pinned")) {
      continue;
    }
    std::optional<Page> page = PageOf(*tab);
    if (!page) {
      continue;
    }
    --budget;
    if (essential) {
      // One grid per container in Zen, one for every Space in Bro.
      if (std::ranges::none_of(result.favorites,
                               [&](const spaces::Favorite& favorite) {
                                 return favorite.url == page->url;
                               })) {
        result.favorites.push_back(
            spaces::MakeFavorite(page->title, page->url));
      }
      continue;
    }
    auto space = space_index.find(Text(*tab, "zenWorkspace"));
    const size_t index = space == space_index.end() ? 0 : space->second;
    spaces::PinnedTree& tree = result.spaces[index].pinned;
    // Its folders, made with their first tab: an empty one is not imported.
    std::string parent;
    for (const std::string& id :
         FolderPath(folders, Text(*tab, "groupId"))) {
      std::string& entry_id = made[{index, id}];
      if (entry_id.empty()) {
        spaces::PinnedEntry folder = spaces::PinnedEntry::Folder(
            folders[id].name.empty() ? base::UTF16ToUTF8(Tr(u"Dossier"))
                                     : folders[id].name);
        folder.expanded = false;
        entry_id = folder.id;
        if (spaces::PinnedEntry* into = spaces::FindEntry(tree, parent)) {
          into->children.push_back(std::move(folder));
        } else {
          tree.push_back(std::move(folder));
        }
      }
      parent = entry_id;
    }
    spaces::PinnedEntry site =
        spaces::PinnedEntry::Site(page->title, page->url);
    site.renamed = page->renamed;
    if (spaces::PinnedEntry* into = spaces::FindEntry(tree, parent)) {
      into->children.push_back(std::move(site));
    } else {
      tree.push_back(std::move(site));
    }
  }
  for (spaces::Space& space : result.spaces) {
    spaces::LimitFolderDepth(space.pinned, spaces::kMaxFolderDepth);
  }
  return result;
}

// Before its session kept them, Zen wrote its Spaces and pinned tabs in two
// tables of its own in places.sqlite: put as its session has them since.
std::optional<spaces::ArcImport> ReadOldZenSpaces(
    const base::FilePath& profile) {
  DatabaseCopy copy;
  if (copy.Open(profile.Append("places.sqlite")) != ReadStatus::kOk ||
      !copy.Has("zen_workspaces", {"uuid", "name"})) {
    return std::nullopt;
  }
  const char* order =
      copy.Has("zen_workspaces", {"position"}) ? "position" : "id";
  const char* colors =
      copy.Has("zen_workspaces", {"theme_colors"}) ? "theme_colors" : "''";
  base::ListValue spaces;
  sql::Statement space(copy.db().GetUniqueStatement(
      base::StrCat({"SELECT uuid, name, ", colors,
                    " FROM zen_workspaces ORDER BY ", order, " LIMIT 1000"})));
  while (space.Step()) {
    // In order already: no "position".
    base::DictValue dict = base::DictValue()
                               .Set("uuid", space.ColumnString(0))
                               .Set("name", space.ColumnString(1));
    if (std::optional<base::ListValue> gradient = base::JSONReader::ReadList(
            space.ColumnString(2), base::JSON_REPLACE_INVALID_CHARACTERS)) {
      dict.SetByDottedPath("theme.gradientColors", *std::move(gradient));
    }
    spaces.Append(std::move(dict));
  }

  base::ListValue folders;
  base::ListValue tabs;
  if (copy.Has("zen_pins", {"uuid", "title", "url", "workspace_uuid",
                            "position", "is_essential"})) {
    const char* group = copy.Has("zen_pins", {"is_group"}) ? "is_group" : "0";
    const char* edited =
        copy.Has("zen_pins", {"edited_title"}) ? "edited_title" : "0";
    const char* parent = copy.Has("zen_pins", {"folder_parent_uuid"})
                             ? "folder_parent_uuid"
                             : "''";
    sql::Statement pin(copy.db().GetUniqueStatement(base::StrCat(
        {"SELECT uuid, title, url, workspace_uuid, is_essential, ", group,
         ", ", edited, ", ", parent, " FROM zen_pins ORDER BY position LIMIT ",
         base::NumberToString(2 * kMaxTabs)})));
    while (pin.Step()) {
      const std::string title = pin.ColumnString(1);
      const std::string inside = pin.ColumnString(7);
      if (pin.ColumnBool(5)) {
        folders.Append(base::DictValue()
                           .Set("id", pin.ColumnString(0))
                           .Set("name", title)
                           .Set("parentId", inside));
        continue;
      }
      base::DictValue tab =
          base::DictValue()
              .Set("zenWorkspace", pin.ColumnString(3))
              .Set("pinned", true)
              .Set("zenEssential", pin.ColumnBool(4))
              .Set("groupId", inside)
              .Set("entries", base::ListValue().Append(
                                  base::DictValue()
                                      .Set("url", pin.ColumnString(2))
                                      .Set("title", title)));
      if (pin.ColumnBool(6)) {
        tab.Set("zenStaticLabel", title);
      }
      tabs.Append(std::move(tab));
    }
  }
  return SpacesOf(base::DictValue()
                      .Set("spaces", std::move(spaces))
                      .Set("folders", std::move(folders))
                      .Set("tabs", std::move(tabs)));
}

}  // namespace

std::optional<spaces::ArcImport> ParseZenSession(std::string_view json) {
  // A title cut in the middle of an emoji is no reason to lose the rest.
  std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(json, base::JSON_REPLACE_INVALID_CHARACTERS);
  const base::DictValue* holder = root ? SpacesHolder(*root) : nullptr;
  return holder ? SpacesOf(*holder) : std::nullopt;
}

std::optional<spaces::ArcImport> ReadZenSpaces(const base::FilePath& profile) {
  // The newest format first; then the copies kept beside each.
  for (const char* file :
       {"zen-sessions.jsonlz4", "zen-sessions-backup/clean.jsonlz4",
        "sessionstore-backups/recovery.jsonlz4", "sessionstore.jsonlz4",
        "sessionstore-backups/previous.jsonlz4"}) {
    std::string content;
    if (!base::ReadFileToStringWithMaxSize(profile.Append(file), &content,
                                           kMaxFileSize)) {
      continue;
    }
    std::optional<std::string> json =
        DecodeMozLz4(base::as_byte_span(content));
    if (!json) {
      continue;
    }
    if (std::optional<spaces::ArcImport> zen = ParseZenSession(*json)) {
      return zen;
    }
  }
  return ReadOldZenSpaces(profile);
}

}  // namespace bro::importer
