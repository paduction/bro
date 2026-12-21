#include "bro/browser/adblock/list_manifest.h"

#include <algorithm>
#include <utility>

#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "crypto/hash.h"
#include "net/base/url_util.h"
#include "url/url_constants.h"

namespace bro::adblock {

namespace {

constexpr char kMirror[] = "https://browith.me/adblock/";
constexpr int kFormat = 1;
constexpr size_t kMaxLists = 16;

constexpr base::TimeDelta kCheckEvery = base::Days(1);
constexpr base::TimeDelta kFirstRetry = base::Minutes(15);

// "easylist", "liste_fr", "easylist-a216fb192e8705a6".
bool IsPlainName(std::string_view name) {
  return !name.empty() && name.size() <= 80 &&
         std::ranges::all_of(name, [](char c) {
           return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '_' ||
                  c == '-';
         });
}

// "lists/NAME.txt" and nothing else: no other folder, no "..", no query.
bool IsListPath(std::string_view path) {
  constexpr std::string_view kStart = "lists/";
  constexpr std::string_view kEnd = ".txt";
  return path.size() > kStart.size() + kEnd.size() &&
         path.starts_with(kStart) && path.ends_with(kEnd) &&
         IsPlainName(path.substr(
             kStart.size(), path.size() - kStart.size() - kEnd.size()));
}

}  // namespace

ListManifest::ListManifest() = default;
ListManifest::ListManifest(const ListManifest&) = default;
ListManifest::ListManifest(ListManifest&&) = default;
ListManifest& ListManifest::operator=(const ListManifest&) = default;
ListManifest& ListManifest::operator=(ListManifest&&) = default;
ListManifest::~ListManifest() = default;

std::optional<ListManifest> ParseListManifest(std::string_view json) {
  if (json.size() > kMaxManifestSize) {
    return std::nullopt;
  }
  const std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!dict || dict->FindInt("format") != kFormat) {
    return std::nullopt;
  }
  ListManifest manifest;
  const std::string* version = dict->FindString("version");
  const base::ListValue* lists = dict->FindList("lists");
  if (!version || !IsListVersion(*version) || !lists || lists->empty() ||
      lists->size() > kMaxLists) {
    return std::nullopt;
  }
  manifest.version = *version;
  for (const base::Value& value : *lists) {
    const base::DictValue* item = value.GetIfDict();
    const std::string* id = item ? item->FindString("id") : nullptr;
    const std::string* path = item ? item->FindString("path") : nullptr;
    const std::string* sha256 = item ? item->FindString("sha256") : nullptr;
    const std::optional<int> size =
        item ? item->FindInt("size") : std::nullopt;
    if (!id || !IsPlainName(*id) || !path || !IsListPath(*path) || !sha256 ||
        !IsSha256(*sha256) || !size || *size <= 0 ||
        static_cast<size_t>(*size) > kMaxListSize ||
        std::ranges::contains(manifest.lists, *id, &ListManifest::List::id)) {
      return std::nullopt;
    }
    manifest.lists.push_back(
        {*id, *path, static_cast<size_t>(*size), *sha256});
  }
  return manifest;
}

bool IsListVersion(std::string_view version) {
  // "2026.12.18.2154"
  constexpr std::string_view kForm = "dddd.dd.dd.dddd";
  return version.size() == kForm.size() &&
         std::ranges::equal(version, kForm, [](char c, char form) {
           return form == 'd' ? base::IsAsciiDigit(c) : c == form;
         });
}

std::optional<base::Time> ListVersionTime(std::string_view version) {
  if (!IsListVersion(version)) {
    return std::nullopt;
  }
  base::Time::Exploded date = {};
  base::Time time;
  if (!base::StringToInt(version.substr(0, 4), &date.year) ||
      !base::StringToInt(version.substr(5, 2), &date.month) ||
      !base::StringToInt(version.substr(8, 2), &date.day_of_month) ||
      !base::StringToInt(version.substr(11, 2), &date.hour) ||
      !base::StringToInt(version.substr(13, 2), &date.minute) ||
      !base::Time::FromUTCExploded(date, &time)) {
    return std::nullopt;
  }
  return time;
}

bool IsSha256(std::string_view text) {
  return text.size() == 2 * crypto::hash::kSha256Size &&
         std::ranges::all_of(text, [](char c) {
           return base::IsAsciiDigit(c) || (c >= 'a' && c <= 'f');
         });
}

std::string Sha256Hex(std::string_view data) {
  return base::HexEncodeLower(crypto::hash::Sha256(data));
}

bool MatchesList(const ListManifest::List& list, std::string_view data) {
  return data.size() == list.size && Sha256Hex(data) == list.sha256;
}

GURL MirrorUrl(std::optional<std::string_view> switch_value) {
  if (!switch_value) {
    return GURL(kMirror);
  }
  const GURL url(*switch_value);
  return url.SchemeIs(url::kHttpScheme) && net::IsLocalhost(url) ? url
                                                                  : GURL();
}

base::TimeDelta NextCheckDelay(int failures) {
  if (failures <= 0) {
    return kCheckEvery;
  }
  // 15 min × 2^7 is already more than a day.
  return std::min(kCheckEvery, kFirstRetry * (1 << std::min(failures - 1, 7)));
}

}  // namespace bro::adblock
