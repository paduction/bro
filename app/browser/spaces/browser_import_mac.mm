#include "bro/browser/spaces/browser_import.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <iterator>
#include <utility>

#include "base/apple/foundation_util.h"
#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ui/bro_strings.h"

namespace bro::spaces {

namespace {

constexpr size_t kMaxSites = 5000;

NSString* StringFor(NSDictionary* dict, NSString* key) {
  return base::apple::ObjCCast<NSString>(dict[key]);
}

// Safari's lists ("WebBookmarkTypeList") and sites ("WebBookmarkTypeLeaf");
// not its proxies (History) nor its reading list.
void AddSafariNode(NSDictionary* node, PinnedTree& into, size_t& sites) {
  NSString* type = StringFor(node, @"WebBookmarkType");
  if (sites >= kMaxSites) {
    return;
  }
  if ([type isEqualToString:@"WebBookmarkTypeLeaf"]) {
    const GURL url(base::SysNSStringToUTF8(StringFor(node, @"URLString")));
    NSDictionary* uri =
        base::apple::ObjCCast<NSDictionary>(node[@"URIDictionary"]);
    NSString* title = uri ? StringFor(uri, @"title") : nil;
    if (url.is_valid() && url.SchemeIsHTTPOrHTTPS()) {
      into.push_back(PinnedEntry::Site(
          title.length ? base::SysNSStringToUTF8(title)
                       : std::string(url.host()),
          url.spec()));
      ++sites;
    }
    return;
  }
  if (![type isEqualToString:@"WebBookmarkTypeList"]) {
    return;
  }
  PinnedEntry folder =
      PinnedEntry::Folder(base::SysNSStringToUTF8(StringFor(node, @"Title")));
  folder.expanded = false;
  for (id child in base::apple::ObjCCast<NSArray>(node[@"Children"])) {
    if (NSDictionary* dict = base::apple::ObjCCast<NSDictionary>(child)) {
      AddSafariNode(dict, folder.children, sites);
    }
  }
  if (!folder.children.empty()) {
    into.push_back(std::move(folder));
  }
}

}  // namespace

std::optional<PinnedTree> ReadSafariBookmarks(const base::FilePath& plist,
                                              bool* denied) {
  *denied = false;
  NSError* error = nil;
  NSData* data = [NSData
      dataWithContentsOfURL:base::apple::FilePathToNSURL(plist)
                    options:0
                      error:&error];
  if (!data) {
    // Without Full Disk Access, macOS refuses even to read it.
    *denied = [error.domain isEqualToString:NSCocoaErrorDomain] &&
              error.code == NSFileReadNoPermissionError;
    return std::nullopt;
  }
  NSDictionary* root = base::apple::ObjCCast<NSDictionary>(
      [NSPropertyListSerialization propertyListWithData:data
                                                options:0
                                                 format:nil
                                                  error:nil]);
  if (!root) {
    return std::nullopt;
  }
  PinnedTree tree;
  size_t sites = 0;
  for (id child in base::apple::ObjCCast<NSArray>(root[@"Children"])) {
    NSDictionary* list = base::apple::ObjCCast<NSDictionary>(child);
    NSString* title = list ? StringFor(list, @"Title") : nil;
    if (!list || [title isEqualToString:@"com.apple.ReadingList"]) {
      continue;
    }
    PinnedTree list_tree;
    AddSafariNode(list, list_tree, sites);
    if (list_tree.empty() || !list_tree.front().is_folder()) {
      // A site at the top: kept as it is.
      std::ranges::move(list_tree, std::back_inserter(tree));
    } else if ([title isEqualToString:@"BookmarksBar"]) {
      // The bar's sites at the top, as in Safari's bar.
      std::ranges::move(list_tree.front().children, std::back_inserter(tree));
    } else {
      if ([title isEqualToString:@"BookmarksMenu"]) {
        list_tree.front().title = base::UTF16ToUTF8(Tr(u"Autres favoris"));
      }
      tree.push_back(std::move(list_tree.front()));
    }
  }
  return tree;
}

void OpenFullDiskAccessSettings() {
  [NSWorkspace.sharedWorkspace
      openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple."
                                   @"settings.PrivacySecurity.extension?"
                                   @"Privacy_AllFiles"]];
}

}  // namespace bro::spaces
