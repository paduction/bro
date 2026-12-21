#ifndef BRO_BROWSER_ADBLOCK_LIST_MANIFEST_H_
#define BRO_BROWSER_ADBLOCK_LIST_MANIFEST_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/time/time.h"
#include "url/gurl.h"

// What the mirror of the filter lists says (docs/ANTIPUB-MIROIR.md, written
// by site/static/adblock/update.php), checked before anything is fetched.
namespace bro::adblock {

inline constexpr size_t kMaxManifestSize = 64 * 1024;
// network::SimpleURLLoader::kMaxBoundedStringDownloadSize: EasyList, the
// longest, is 2.2 MB.
inline constexpr size_t kMaxListSize = 5 * 1024 * 1024;

struct ListManifest {
  struct List {
    std::string id;      // "easylist"
    std::string path;    // "lists/easylist-a216fb192e8705a6.txt"
    size_t size = 0;
    std::string sha256;  // Lowercase hexadecimal.

    // EasyPrivacy: what it blocks counts as trackers.
    bool trackers() const { return id.contains("privacy"); }
  };

  ListManifest();
  ListManifest(const ListManifest&);
  ListManifest(ListManifest&&);
  ListManifest& operator=(const ListManifest&);
  ListManifest& operator=(ListManifest&&);
  ~ListManifest();

  std::string version;  // "2026.12.18.2154"
  std::vector<List> lists;
};

// Nothing if the manifest is of another format, or if anything in it is not
// exactly as expected.
std::optional<ListManifest> ParseListManifest(std::string_view json);

// Versions are a UTC date and time, the same for the lists in the app and the
// mirror's, so that they compare as text.
bool IsListVersion(std::string_view version);
std::optional<base::Time> ListVersionTime(std::string_view version);

bool IsSha256(std::string_view text);
std::string Sha256Hex(std::string_view data);

// Whether `data` is the file `list` describes.
bool MatchesList(const ListManifest::List& list, std::string_view data);

// The mirror: Bro's site, or, for tests, `switch_value`
// (--bro-adblock-mirror), a plain http server of this Mac. Invalid if the
// switch gives anything else.
GURL MirrorUrl(std::optional<std::string_view> switch_value);

// How long after a check to make the next one: a day, or less after
// `failures` in a row (15 min, then twice as long each time).
base::TimeDelta NextCheckDelay(int failures);

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_LIST_MANIFEST_H_
