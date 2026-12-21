#include "bro/browser/spaces/browser_import.h"

#include <algorithm>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/json/json_reader.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/browser/ui/bro_strings.h"
#include "sql/database.h"
#include "sql/statement.h"

namespace bro::spaces {

namespace {

// A bookmarks bar can hold thousands; Bro keeps this many.
constexpr size_t kMaxSites = 5000;

void AddChromiumNode(const base::DictValue& node,
                     PinnedTree& into,
                     size_t& sites) {
  const std::string* type = node.FindString("type");
  const std::string* name = node.FindString("name");
  if (!type || sites >= kMaxSites) {
    return;
  }
  if (*type == "url") {
    const std::string* url = node.FindString("url");
    const GURL gurl(url ? *url : std::string());
    if (gurl.is_valid() && gurl.SchemeIsHTTPOrHTTPS()) {
      into.push_back(PinnedEntry::Site(
          name && !name->empty() ? *name : std::string(gurl.host()),
          gurl.spec()));
      ++sites;
    }
    return;
  }
  if (*type != "folder") {
    return;
  }
  PinnedEntry folder = PinnedEntry::Folder(name ? *name : std::string());
  folder.expanded = false;
  if (const base::ListValue* children = node.FindList("children")) {
    for (const base::Value& child : *children) {
      if (child.is_dict()) {
        AddChromiumNode(child.GetDict(), folder.children, sites);
      }
    }
  }
  if (!folder.children.empty()) {
    into.push_back(std::move(folder));
  }
}

// Every site under `entry` (its own when a site), in order.
void CollectSites(PinnedEntry& entry, PinnedTree& out) {
  if (!entry.is_folder()) {
    out.push_back(std::move(entry));
    return;
  }
  for (PinnedEntry& child : entry.children) {
    CollectSites(child, out);
  }
}

void LimitDepth(PinnedTree& tree, int levels) {
  PinnedTree kept;
  for (PinnedEntry& entry : tree) {
    if (!entry.is_folder()) {
      kept.push_back(std::move(entry));
    } else if (levels <= 0) {
      CollectSites(entry, kept);
    } else {
      LimitDepth(entry.children, levels - 1);
      kept.push_back(std::move(entry));
    }
  }
  tree = std::move(kept);
}

void AddUrls(const PinnedTree& tree, std::vector<GURL>& out) {
  for (const PinnedEntry& entry : tree) {
    if (entry.is_folder()) {
      AddUrls(entry.children, out);
    } else {
      out.emplace_back(entry.url);
    }
  }
}

}  // namespace

std::optional<PinnedTree> ParseChromiumBookmarks(std::string_view json) {
  std::optional<base::Value> root = base::JSONReader::Read(json, 0);
  const base::DictValue* dict = root ? root->GetIfDict() : nullptr;
  const base::DictValue* roots = dict ? dict->FindDict("roots") : nullptr;
  if (!roots) {
    return std::nullopt;
  }
  PinnedTree tree;
  size_t sites = 0;
  // The bookmarks bar's at the top; the other lists in their folder.
  if (const base::DictValue* bar = roots->FindDict("bookmark_bar")) {
    PinnedTree bar_tree;
    AddChromiumNode(*bar, bar_tree, sites);
    if (!bar_tree.empty()) {
      tree = std::move(bar_tree.front().children);
    }
  }
  const std::pair<const char*, std::u16string> others[] = {
      {"other", Tr(u"Autres favoris")},
      {"synced", Tr(u"Favoris sur mobile")},
  };
  for (const auto& [key, title] : others) {
    if (const base::DictValue* list = roots->FindDict(key)) {
      PinnedTree list_tree;
      AddChromiumNode(*list, list_tree, sites);
      if (!list_tree.empty()) {
        list_tree.front().title = base::UTF16ToUTF8(title);
        tree.push_back(std::move(list_tree.front()));
      }
    }
  }
  return tree;
}

void LimitFolderDepth(PinnedTree& tree, int levels) {
  LimitDepth(tree, levels);
}

std::vector<GURL> SiteUrls(const PinnedTree& tree) {
  std::vector<GURL> urls;
  AddUrls(tree, urls);
  return urls;
}

std::vector<SiteIcon> ReadChromiumIcons(const base::FilePath& favicons,
                                        const std::vector<GURL>& pages) {
  std::vector<SiteIcon> icons;
  base::ScopedTempDir temp;
  if (pages.empty() || !base::PathExists(favicons) ||
      !temp.CreateUniqueTempDir()) {
    return icons;
  }
  const base::FilePath copy = temp.GetPath().Append("Favicons");
  if (!base::CopyFile(favicons, copy)) {
    return icons;
  }
  sql::Database db(sql::DatabaseOptions().set_read_only(true),
                   /*tag=*/"Thumbnail");
  if (!db.Open(copy)) {
    return icons;
  }
  // The page's favicon (else another of its icons) nearest to 32 px.
  const std::string select =
      "SELECT f.url, b.image_data FROM icon_mapping m "
      "JOIN favicons f ON f.id = m.icon_id "
      "JOIN favicon_bitmaps b ON b.icon_id = f.id WHERE m.page_url ";
  const std::string order =
      " AND length(b.image_data) > 0 "
      "ORDER BY f.icon_type != 1, abs(b.width - 32) LIMIT 1";
  const std::string exact = select + "= ?" + order;
  const std::string site = select + ">= ? AND m.page_url < ?" + order;
  for (const GURL& page : pages) {
    sql::Statement statement(db.GetUniqueStatement(exact));
    statement.BindString(0, page.spec());
    bool found = statement.Step();
    if (!found) {
      // A page of its site: the URLs from "https://host/" up to the next
      // character after "/".
      const std::string origin = page.GetWithEmptyPath().spec();
      statement.Assign(db.GetUniqueStatement(site));
      statement.BindString(0, origin);
      statement.BindString(1, origin.substr(0, origin.size() - 1) + "0");
      found = statement.Step();
    }
    if (found) {
      const base::span<const uint8_t> png = statement.ColumnBlob(1);
      icons.push_back({page, GURL(statement.ColumnString(0)),
                       std::string(png.begin(), png.end())});
    }
  }
  return icons;
}

base::FilePath ChromiumProfile(const base::FilePath& user_data) {
  std::string name = "Default";
  std::string local_state;
  if (base::ReadFileToString(user_data.Append("Local State"), &local_state)) {
    std::optional<base::Value> state = base::JSONReader::Read(local_state, 0);
    const std::string* last_used =
        state && state->is_dict()
            ? state->GetDict().FindStringByDottedPath("profile.last_used")
            : nullptr;
    if (last_used && !last_used->empty() &&
        base::PathExists(user_data.Append(*last_used).Append("Bookmarks"))) {
      name = *last_used;
    }
  }
  base::FilePath profile = user_data.Append(name);
  if (base::PathExists(profile.Append("Bookmarks"))) {
    return profile;
  }
  // Opera keeps its profile in its folder itself.
  return base::PathExists(user_data.Append("Bookmarks")) ? user_data
                                                         : base::FilePath();
}

BookmarksImport ReadBookmarks(const BrowserSource& source) {
  BookmarksImport result;
  std::optional<PinnedTree> tree;
  if (source.safari) {
#if BUILDFLAG(IS_MAC)
    tree = ReadSafariBookmarks(source.profile.Append("Bookmarks.plist"),
                               &result.denied);
#endif
  } else {
    std::string json;
    if (base::ReadFileToString(source.profile.Append("Bookmarks"), &json)) {
      tree = ParseChromiumBookmarks(json);
    }
  }
  if (!tree) {
    return result;
  }
  // Into the browser's folder: one level fewer.
  LimitFolderDepth(*tree, kMaxFolderDepth - 1);
  result.tree = std::move(*tree);
  if (!source.safari) {
    result.icons = ReadChromiumIcons(source.profile.Append("Favicons"),
                                     SiteUrls(result.tree));
  }
  return result;
}

}  // namespace bro::spaces
