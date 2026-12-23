#include "bro/browser/import/import_source.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <utility>

#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/spaces/arc_import.h"
#include "bro/browser/spaces/import_root.h"
#include "sql/statement.h"

namespace bro::importer {

namespace {

// A settings file larger than this is not one.
constexpr size_t kMaxFileSize = 64 * 1024 * 1024;

// Chromium's family: its name, its folder in ~/Library/Application Support,
// and the account of its "<account> Safe Storage" item in the keychain.
struct Family {
  const char* name;
  const char* folder;
  const char* account;
};
constexpr Family kFamily[] = {
    {"Chrome", "Google/Chrome", "Chrome"},
    {"Brave", "BraveSoftware/Brave-Browser", "Brave"},
    {"Dia", "Dia/User Data", "Dia"},
    {"Edge", "Microsoft Edge", "Microsoft Edge"},
    {"Vivaldi", "Vivaldi", "Vivaldi"},
    {"Opera", "com.operasoftware.Opera", "Opera"},
    {"Comet", "Comet", "Comet"},
    {"Chromium", "Chromium", "Chromium"},
};

std::string SafeStorageService(std::string_view account) {
  return std::string(account) + " Safe Storage";
}

// Any file a Chromium profile with something to import has.
bool HasChromiumData(const base::FilePath& profile) {
  return std::ranges::any_of(
      std::initializer_list<const char*>{"Bookmarks", "History", "Login Data",
                                         "Cookies"},
      [&](const char* file) { return base::PathExists(profile.Append(file)); });
}

// `name` is a folder of the browser's folder itself, not a way out of it.
bool IsPlainFolderName(const std::string& name) {
  return !name.empty() && name != "." && name != ".." &&
         name.find('/') == std::string::npos;
}

// "Chrome (Travail)".
std::string NameOf(const std::string& browser, const ProfileFolder& profile) {
  return profile.name.empty() ? browser : browser + " (" + profile.name + ")";
}

// Which of Arc's `profiles` its first Space uses; the first one when Arc does
// not say.
size_t FirstSpaceProfile(const std::vector<base::FilePath>& profiles) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(spaces::ArcSidebarPath(), &json,
                                         kMaxFileSize)) {
    return 0;
  }
  const std::optional<spaces::ArcImport> arc = spaces::ParseArcSidebar(json);
  if (!arc) {
    return 0;
  }
  for (size_t i = 0; i < profiles.size(); ++i) {
    if (profiles[i].BaseName().value() == arc->profile_folders.front()) {
      return i;
    }
  }
  return 0;
}

}  // namespace

std::vector<DataType> TypesOf(const ImportSource& source) {
  switch (source.kind) {
    case SourceKind::kArc:
      if (source.profiles.empty()) {
        return {DataType::kSpaces, DataType::kArchive};
      }
      return {DataType::kSpaces,    DataType::kArchive, DataType::kHistory,
              DataType::kPasswords, DataType::kCookies,
              DataType::kSearchEngines};
    case SourceKind::kChromium:
      return {DataType::kBookmarks, DataType::kHistory,
              DataType::kPasswords, DataType::kCookies,
              DataType::kExtensions, DataType::kSearchEngines};
    case SourceKind::kSafari:
      return {DataType::kBookmarks, DataType::kHistory};
    case SourceKind::kFirefox:
      return {DataType::kBookmarks, DataType::kHistory, DataType::kPasswords,
              DataType::kCookies};
    case SourceKind::kZen:
      return {DataType::kSpaces, DataType::kBookmarks, DataType::kHistory,
              DataType::kPasswords, DataType::kCookies};
    case SourceKind::kFile: {
      const base::FilePath& file = source.profiles.front();
      if (file.MatchesExtension(".csv")) {
        return {DataType::kPasswords};
      }
      if (file.MatchesExtension(".html") || file.MatchesExtension(".htm")) {
        return {DataType::kBookmarks};
      }
      if (file.MatchesExtension(".json")) {
        return {DataType::kHistory};
      }
      // Safari's archive.
      return {DataType::kBookmarks, DataType::kHistory, DataType::kPasswords};
    }
  }
}

std::vector<ProfileFolder> ChromiumProfiles(
    const base::FilePath& user_data) {
  std::vector<ProfileFolder> profiles;
  std::string last_used;
  std::string json;
  if (base::ReadFileToStringWithMaxSize(user_data.Append("Local State"), &json,
                                        kMaxFileSize)) {
    std::optional<base::DictValue> state = base::JSONReader::ReadDict(json, 0);
    if (state) {
      if (const std::string* name =
              state->FindStringByDottedPath("profile.last_used")) {
        last_used = *name;
      }
      if (const base::DictValue* cache =
              state->FindDictByDottedPath("profile.info_cache")) {
        for (auto [folder, info] : *cache) {
          if (!IsPlainFolderName(folder)) {
            continue;
          }
          const base::FilePath path = user_data.Append(folder);
          if (!HasChromiumData(path)) {
            continue;
          }
          const std::string* name =
              info.is_dict() ? info.GetDict().FindString("name") : nullptr;
          profiles.push_back({name && !name->empty() ? *name : folder, path});
        }
      }
    }
  }
  if (profiles.empty()) {
    // No list to read. Opera keeps its profile in its folder itself.
    for (const base::FilePath& path :
         {user_data.Append("Default"), user_data}) {
      if (HasChromiumData(path)) {
        profiles.push_back({std::string(), path});
        break;
      }
    }
    return profiles;
  }
  std::ranges::stable_partition(
      profiles, [&](const ProfileFolder& profile) {
        return profile.path.BaseName().value() == last_used;
      });
  if (profiles.size() == 1) {
    profiles.front().name.clear();
  }
  return profiles;
}

MozillaIni ParseMozillaIni(const std::string& ini) {
  struct Section {
    MozillaIni::Entry entry;
    bool is_default = false;
  };
  MozillaIni result;
  std::vector<std::string> installs;
  std::vector<Section> sections;
  bool in_install = false;
  bool in_profile = false;
  for (std::string_view line : base::SplitStringPiece(
           ini, "\r\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (line.starts_with('[')) {
      in_install = line.starts_with("[Install");
      in_profile = line.starts_with("[Profile");
      if (in_profile) {
        sections.emplace_back();
      }
      continue;
    }
    const size_t equals = line.find('=');
    if (equals == std::string_view::npos) {
      continue;
    }
    const std::string_view key = line.substr(0, equals);
    const std::string_view value = line.substr(equals + 1);
    if (in_install && key == "Default") {
      installs.emplace_back(value);
    } else if (in_profile && key == "Path") {
      sections.back().entry.path = std::string(value);
    } else if (in_profile && key == "Name") {
      sections.back().entry.name = std::string(value);
    } else if (in_profile && key == "Default") {
      sections.back().is_default = value == "1";
    } else if (in_profile && key == "StoreID" &&
               !std::ranges::contains(result.groups, value)) {
      result.groups.emplace_back(value);
    }
  }
  // The one each installed Firefox opens, then the default of old.
  auto rank = [&](const Section& section) {
    return std::ranges::contains(installs, section.entry.path) ? 0
           : section.is_default                                 ? 1
                                                                : 2;
  };
  std::ranges::stable_sort(sections, {}, rank);
  for (Section& section : sections) {
    if (!section.entry.path.empty()) {
      result.profiles.push_back(std::move(section.entry));
    }
  }
  return result;
}

std::vector<ProfileFolder> MozillaProfiles(const base::FilePath& root) {
  std::vector<ProfileFolder> profiles;
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(root.Append("profiles.ini"), &text,
                                         kMaxFileSize)) {
    return profiles;
  }
  MozillaIni ini = ParseMozillaIni(text);
  for (const std::string& group : ini.groups) {
    if (!IsPlainFolderName(group)) {
      continue;
    }
    DatabaseCopy copy;
    if (copy.Open(root.Append("Profile Groups").Append(group + ".sqlite")) !=
            ReadStatus::kOk ||
        !copy.Has("Profiles", {"id", "path", "name"})) {
      continue;
    }
    sql::Statement row(copy.db().GetUniqueStatement(
        "SELECT path, name FROM Profiles ORDER BY id LIMIT 100"));
    while (row.Step()) {
      MozillaIni::Entry entry{row.ColumnString(1), row.ColumnString(0)};
      auto known = std::ranges::find(ini.profiles, entry.path,
                                     &MozillaIni::Entry::path);
      if (known != ini.profiles.end()) {
        // The name the user gave it.
        known->name = std::move(entry.name);
      } else if (!entry.path.empty()) {
        ini.profiles.push_back(std::move(entry));
      }
    }
  }
  for (const MozillaIni::Entry& entry : ini.profiles) {
    const base::FilePath path(entry.path);
    if (path.ReferencesParent()) {
      continue;
    }
    const base::FilePath profile =
        path.IsAbsolute() ? path : root.Append(path);
    if (base::PathExists(profile.Append("places.sqlite"))) {
      profiles.push_back({entry.name.empty() ? profile.BaseName().value()
                                             : entry.name,
                          profile});
    }
  }
  if (profiles.size() == 1) {
    profiles.front().name.clear();
  }
  return profiles;
}

std::map<std::string, std::string> ArcProfileNames() {
  std::map<std::string, std::string> names;
  const base::FilePath home = spaces::ImportHome();
  if (home.empty()) {
    return names;
  }
  for (ProfileFolder& profile : ChromiumProfiles(
           home.Append("Library/Application Support/Arc/User Data"))) {
    names[profile.path.BaseName().value()] = std::move(profile.name);
  }
  return names;
}

std::vector<ImportSource> DetectImportSources() {
  std::vector<ImportSource> sources;
  const base::FilePath home = spaces::ImportHome();
  if (home.empty()) {
    return sources;
  }
  const base::FilePath app_support =
      home.Append("Library/Application Support");
  if (base::PathExists(spaces::ArcSidebarPath())) {
    ImportSource arc{.kind = SourceKind::kArc,
                     .name = "Arc",
                     .keychain_service = SafeStorageService("Arc"),
                     .keychain_account = "Arc"};
    for (ProfileFolder& profile :
         ChromiumProfiles(app_support.Append("Arc/User Data"))) {
      arc.profiles.push_back(std::move(profile.path));
      arc.profile_names.push_back(std::move(profile.name));
    }
    if (arc.profiles.size() > 1) {
      arc.cookies_profile = FirstSpaceProfile(arc.profiles);
    } else {
      arc.profile_names.clear();
    }
    sources.push_back(std::move(arc));
  }
  for (const Family& browser : kFamily) {
    for (const ProfileFolder& profile :
         ChromiumProfiles(app_support.Append(browser.folder))) {
      sources.push_back(
          {.kind = SourceKind::kChromium,
           .name = NameOf(browser.name, profile),
           .profiles = {profile.path},
           .keychain_service = SafeStorageService(browser.account),
           .keychain_account = browser.account});
    }
  }
  const std::pair<SourceKind, const char*> mozilla[] = {
      {SourceKind::kFirefox, "Firefox"},
      {SourceKind::kZen, "zen"},
  };
  for (const auto& [kind, folder] : mozilla) {
    const std::string browser = kind == SourceKind::kZen ? "Zen" : "Firefox";
    for (const ProfileFolder& profile :
         MozillaProfiles(app_support.Append(folder))) {
      sources.push_back({.kind = kind,
                         .name = NameOf(browser, profile),
                         .profiles = {profile.path}});
    }
  }
  // Its files can be protected, but their folder's name is there to see.
  const base::FilePath safari = home.Append("Library/Safari");
  if (base::PathExists(safari)) {
    sources.push_back({.kind = SourceKind::kSafari,
                       .name = "Safari",
                       .profiles = {safari}});
  }
  return sources;
}

}  // namespace bro::importer
