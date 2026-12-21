#include "bro/browser/import/arc_archive.h"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "bro/browser/import/imported_data.h"
#include "bro/browser/spaces/arc_import.h"
#include "url/gurl.h"

namespace bro::importer {

base::FilePath ArcArchivePath() {
  const base::FilePath sidebar = spaces::ArcSidebarPath();
  return sidebar.empty()
             ? sidebar
             : sidebar.DirName().Append("StorableArchiveItems.json");
}

std::optional<std::vector<spaces::ArchivedTab>> ParseArcArchive(
    std::string_view json) {
  std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  // As its other lists: an id, then its object.
  const base::ListValue* items = root ? root->FindList("items") : nullptr;
  if (!items) {
    return std::nullopt;
  }
  std::vector<spaces::ArchivedTab> tabs;
  for (const base::Value& value : *items) {
    const base::DictValue* item = value.GetIfDict();
    const base::DictValue* sidebar_item =
        item ? item->FindDict("sidebarItem") : nullptr;
    const base::DictValue* tab =
        sidebar_item ? sidebar_item->FindDictByDottedPath("data.tab")
                     : nullptr;
    const std::string* url = tab ? tab->FindString("savedURL") : nullptr;
    // Seconds since January 1st 2001, as Apple counts.
    const std::optional<double> archived =
        item ? item->FindDouble("archivedAt") : std::nullopt;
    if (!url || !archived || *archived <= 0) {
      // A folder, a note…
      continue;
    }
    const GURL page = HistoryUrl(GURL(*url));
    if (page.is_empty()) {
      continue;
    }
    spaces::ArchivedTab result;
    result.url = page.spec();
    const std::string* title = sidebar_item->FindString("title");
    if (!title || title->empty()) {
      title = tab->FindString("savedTitle");
    }
    result.title = title && !title->empty() ? *title : std::string(page.host());
    if (const std::string* space =
            item->FindStringByDottedPath("source.space._0")) {
      result.space_id = *space;
    }
    result.archived = base::Time::FromCFAbsoluteTime(*archived);
    tabs.push_back(std::move(result));
  }
  std::ranges::stable_sort(tabs, std::ranges::greater(),
                           &spaces::ArchivedTab::archived);
  return tabs;
}

}  // namespace bro::importer
