#include "bro/browser/spaces/arc_import.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/json/json_reader.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "bro/browser/spaces/import_root.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/ui/bro_strings.h"

namespace bro::spaces {

namespace {

// Arc nests tabs deeply; Bro keeps this much.
constexpr int kMaxItems = 2000;

using Items = base::flat_map<std::string, const base::DictValue*>;

// Arc's lists alternate an id (a string) and its object: the objects.
std::vector<const base::DictValue*> Objects(const base::ListValue* list) {
  std::vector<const base::DictValue*> objects;
  if (list) {
    for (const base::Value& value : *list) {
      if (const base::DictValue* dict = value.GetIfDict()) {
        objects.push_back(dict);
      }
    }
  }
  return objects;
}

// The id that follows `key` in Arc's [key, id, key, id…] container lists,
// where a key is a string ("pinned") or an object ({"pinned": {}}).
std::string ContainerAfter(const base::ListValue* list, std::string_view key) {
  if (!list) {
    return std::string();
  }
  for (size_t i = 0; i + 1 < list->size(); ++i) {
    const base::Value& k = (*list)[i];
    const bool match = (k.is_string() && k.GetString() == key) ||
                       (k.is_dict() && k.GetDict().contains(key));
    if (match && (*list)[i + 1].is_string()) {
      return (*list)[i + 1].GetString();
    }
  }
  return std::string();
}

// Without the unread count a page put first when Arc saved it ("(3) Inbox").
std::string WithoutCount(std::string title) {
  if (title.starts_with('(')) {
    const size_t close = title.find(") ");
    if (close != std::string::npos && close > 1 &&
        std::all_of(title.begin() + 1, title.begin() + close,
                    [](char c) { return c >= '0' && c <= '9'; })) {
      title.erase(0, close + 2);
    }
  }
  return title;
}

std::string TitleOf(const base::DictValue& item, const std::string& fallback) {
  if (const std::string* title = item.FindString("title");
      title && !title->empty()) {
    return *title;
  }
  return WithoutCount(fallback);
}

// The pinned entries for `item`'s children at level `depth` (1: the root),
// folders nested up to kMaxFolderDepth levels (deeper folders give their
// sites to their parent).
void AddChildren(const Items& items,
                 const base::DictValue& item,
                 int depth,
                 PinnedTree& out,
                 int& budget) {
  const base::ListValue* children = item.FindList("childrenIds");
  if (!children) {
    return;
  }
  for (const base::Value& id : *children) {
    if (!id.is_string() || budget <= 0) {
      continue;
    }
    auto it = items.find(id.GetString());
    if (it == items.end()) {
      continue;
    }
    const base::DictValue& child = *it->second;
    const base::DictValue* data = child.FindDict("data");
    if (!data) {
      continue;
    }
    --budget;
    if (const base::DictValue* tab = data->FindDict("tab")) {
      const std::string* url = tab->FindString("savedURL");
      if (!url || url->empty()) {
        continue;
      }
      const std::string* saved_title = tab->FindString("savedTitle");
      PinnedEntry site = PinnedEntry::Site(
          TitleOf(child, saved_title ? *saved_title : *url), *url);
      // A title Arc's user gave it stays (as a renamed site).
      site.renamed = child.FindString("title") &&
                     !child.FindString("title")->empty();
      out.push_back(std::move(site));
    } else if (data->FindDict("list")) {
      if (depth > kMaxFolderDepth) {
        AddChildren(items, child, depth, out, budget);
        continue;
      }
      PinnedEntry folder = PinnedEntry::Folder(
          TitleOf(child, base::UTF16ToUTF8(Tr(u"Dossier"))));
      folder.expanded = false;
      AddChildren(items, child, depth + 1, folder.children, budget);
      out.push_back(std::move(folder));
    } else if (data->FindDict("splitView")) {
      // Its pages, as sites side by side in the list.
      AddChildren(items, child, depth, out, budget);
    }
  }
}


// A Space theme's middle color, as a hue; nullopt without a theme.
std::optional<int> ThemeHue(const base::DictValue& space) {
  const base::DictValue* palette = space.FindDictByDottedPath(
      "customInfo.windowTheme.primaryColorPalette.midTone");
  if (!palette) {
    return std::nullopt;
  }
  const std::optional<double> red = palette->FindDouble("red");
  const std::optional<double> green = palette->FindDouble("green");
  const std::optional<double> blue = palette->FindDouble("blue");
  if (!red || !green || !blue) {
    return std::nullopt;
  }
  return OklchHue(*red, *green, *blue);
}

// A Space's "profile": none or {"default": true} for the first one, else
// {"custom": {"_0": {"directoryBasename": "Profile 1"}}}.
std::string ProfileFolder(const base::Value* profile) {
  const base::DictValue* dict = profile ? profile->GetIfDict() : nullptr;
  if (!profile || (dict && dict->contains("default"))) {
    return "Default";
  }
  const std::string* folder =
      dict ? dict->FindStringByDottedPath("custom._0.directoryBasename")
           : nullptr;
  return folder ? *folder : std::string();
}

}  // namespace

base::FilePath ArcSidebarPath() {
  const base::FilePath home = ImportHome();
  return home.empty() ? home
                      : home.Append("Library/Application Support/Arc/"
                                    "StorableSidebar.json");
}

int OklchHue(double red, double green, double blue) {
  // sRGB → linear → OKLab (Björn Ottosson's matrices), then the hue angle.
  auto linear = [](double c) {
    c = std::clamp(c, 0.0, 1.0);
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
  };
  const double r = linear(red), g = linear(green), b = linear(blue);
  const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g +
                             0.0514459929 * b);
  const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g +
                             0.1073969566 * b);
  const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g +
                             0.6299787005 * b);
  const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
  const double bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
  double hue = std::atan2(bb, a) * 180 / M_PI;
  if (hue < 0) {
    hue += 360;
  }
  return static_cast<int>(std::lround(hue)) % 360;
}

std::optional<ArcImport> ParseArcSidebar(std::string_view json) {
  std::optional<base::Value> root =
      base::JSONReader::Read(json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  const base::DictValue* dict = root ? root->GetIfDict() : nullptr;
  const base::ListValue* containers =
      dict ? dict->FindListByDottedPath("sidebar.containers") : nullptr;
  if (!containers) {
    return std::nullopt;
  }
  // The container with the Spaces (the other one is "global").
  const base::DictValue* model = nullptr;
  for (const base::DictValue* container : Objects(containers)) {
    if (container->FindList("spaces") && container->FindList("items")) {
      model = container;
    }
  }
  if (!model) {
    return std::nullopt;
  }
  Items items;
  for (const base::DictValue* item : Objects(model->FindList("items"))) {
    if (const std::string* id = item->FindString("id")) {
      items[*id] = item;
    }
  }

  ArcImport result;
  int budget = kMaxItems;
  // Top apps: a grid per Arc profile, keyed in topAppsContainerIDs by the
  // profile as a Space names it ({"default": true}, or {"custom": …}).
  const base::ListValue* top_apps = model->FindList("topAppsContainerIDs");
  auto top_apps_of = [&](const base::Value& profile) {
    std::vector<Favorite> favorites;
    std::string container;
    for (size_t i = 0; top_apps && i + 1 < top_apps->size(); i += 2) {
      if ((*top_apps)[i] == profile && (*top_apps)[i + 1].is_string()) {
        container = (*top_apps)[i + 1].GetString();
      }
    }
    auto it = items.find(container);
    if (it == items.end()) {
      return favorites;
    }
    PinnedTree tops;
    // Folders flattened: favorites are a grid. Not taken from the pinned
    // sites' share: Spaces of one profile repeat its grid.
    int top_budget = kMaxItems;
    AddChildren(items, *it->second, kMaxFolderDepth + 1, tops, top_budget);
    for (const PinnedEntry& entry : tops) {
      if (!entry.is_folder()) {
        favorites.push_back(MakeFavorite(entry.title, entry.url));
      }
    }
    return favorites;
  };
  const base::Value default_profile(base::DictValue().Set("default", true));
  std::vector<int> used_hues;
  for (const base::DictValue* arc_space : Objects(model->FindList("spaces"))) {
    Space space;
    // With the profile's sign-ins, as a new Space.
    space.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    const std::string* title = arc_space->FindString("title");
    space.name = title && !title->empty()
                     ? *title
                     : "Arc " + std::to_string(result.spaces.size() + 1);
    if (std::optional<int> hue = ThemeHue(*arc_space)) {
      space.hue = NearestSpaceHue(*hue);
    } else {
      // Without a theme: the palette in order, as new Spaces get.
      space.hue = kSpaceHues[result.spaces.size() % kSpaceHues.size()];
    }
    const std::string pinned_id =
        ContainerAfter(arc_space->FindList("containerIDs"), "pinned");
    if (auto it = items.find(pinned_id); it != items.end()) {
      AddChildren(items, *it->second, 1, space.pinned, budget);
    }
    const std::string* arc_id = arc_space->FindString("id");
    result.source_ids.push_back(arc_id ? *arc_id : std::string());
    result.spaces.push_back(std::move(space));
    const base::Value* profile = arc_space->Find("profile");
    result.profile_folders.push_back(ProfileFolder(profile));
    result.space_favorites.push_back(
        top_apps_of(profile ? *profile : default_profile));
  }
  if (result.spaces.empty()) {
    return std::nullopt;
  }
  result.favorites = top_apps_of(default_profile);
  return result;
}

}  // namespace bro::spaces
