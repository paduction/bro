#include "bro/browser/adblock/list_store.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"

namespace bro::adblock {

namespace {

constexpr int kStateFormat = 1;
constexpr size_t kMaxStateSize = 1024 * 1024;
// The compiled lists take about 5 MB (network) and 1.3 MB (cosmetic).
constexpr size_t kMaxRulesSize = 64 * 1024 * 1024;

constexpr char kListsFolder[] = "lists";
constexpr char kRulesFolder[] = "rules";
constexpr char kCombinedFolder[] = "combined";

base::DictValue RulesToValue(const StoredRules& rules) {
  base::DictValue value;
  value.Set("network", rules.network);
  value.Set("cosmetic", rules.cosmetic);
  return value;
}

std::optional<StoredRules> RulesFromValue(const base::DictValue& parent) {
  const base::DictValue* value = parent.FindDict("rules");
  const std::string* network = value ? value->FindString("network") : nullptr;
  const std::string* cosmetic =
      value ? value->FindString("cosmetic") : nullptr;
  auto is_hash = [](const std::string* text) {
    return text && (text->empty() || IsSha256(*text));
  };
  if (!is_hash(network) || !is_hash(cosmetic)) {
    return std::nullopt;
  }
  return StoredRules{*network, *cosmetic};
}

std::optional<StoredState::Lists> ListsFromValue(
    const base::DictValue* value) {
  if (!value) {
    return std::nullopt;
  }
  const std::string* version = value->FindString("version");
  const std::string* bundled = value->FindString("bundled_version");
  const base::ListValue* texts = value->FindList("texts");
  std::optional<StoredRules> rules = RulesFromValue(*value);
  if (!version || !IsListVersion(*version) || !bundled || !texts || !rules ||
      rules->network.empty() || rules->cosmetic.empty()) {
    return std::nullopt;
  }
  StoredState::Lists lists;
  lists.version = *version;
  lists.bundled_version = *bundled;
  lists.rules = *std::move(rules);
  for (const base::Value& text : *texts) {
    if (!text.is_string() || !IsSha256(text.GetString())) {
      return std::nullopt;
    }
    lists.texts.push_back(text.GetString());
  }
  return lists;
}

std::optional<StoredState::User> UserFromValue(const base::DictValue* value) {
  if (!value) {
    return std::nullopt;
  }
  const std::string* text = value->FindString("text");
  const base::ListValue* rejected = value->FindList("rejected_lines");
  std::optional<StoredRules> rules = RulesFromValue(*value);
  if (!text || !IsSha256(*text) || !rejected || !rules) {
    return std::nullopt;
  }
  StoredState::User user;
  user.text = *text;
  user.rules = *std::move(rules);
  user.understood = static_cast<uint32_t>(
      std::max(0, value->FindInt("understood").value_or(0)));
  for (const base::Value& line : *rejected) {
    if (line.is_int() && line.GetInt() > 0) {
      user.rejected_lines.push_back(static_cast<uint32_t>(line.GetInt()));
    }
  }
  return user;
}

}  // namespace

StoredState::StoredState() = default;
StoredState::StoredState(const StoredState&) = default;
StoredState::StoredState(StoredState&&) = default;
StoredState& StoredState::operator=(const StoredState&) = default;
StoredState& StoredState::operator=(StoredState&&) = default;
StoredState::~StoredState() = default;

StoredState::Lists::Lists() = default;
StoredState::Lists::Lists(const Lists&) = default;
StoredState::Lists::Lists(Lists&&) = default;
StoredState::Lists& StoredState::Lists::operator=(const Lists&) = default;
StoredState::Lists& StoredState::Lists::operator=(Lists&&) = default;
StoredState::Lists::~Lists() = default;

StoredState::User::User() = default;
StoredState::User::User(const User&) = default;
StoredState::User::User(User&&) = default;
StoredState::User& StoredState::User::operator=(const User&) = default;
StoredState::User& StoredState::User::operator=(User&&) = default;
StoredState::User::~User() = default;

std::string StateToJson(const StoredState& state) {
  base::DictValue value;
  value.Set("format", kStateFormat);
  value.Set("compiler", kCompilerVersion);
  if (state.lists) {
    base::DictValue lists;
    lists.Set("version", state.lists->version);
    lists.Set("bundled_version", state.lists->bundled_version);
    base::ListValue texts;
    for (const std::string& text : state.lists->texts) {
      texts.Append(text);
    }
    lists.Set("texts", std::move(texts));
    lists.Set("rules", RulesToValue(state.lists->rules));
    value.Set("lists", std::move(lists));
  }
  if (state.user) {
    base::DictValue user;
    user.Set("text", state.user->text);
    user.Set("rules", RulesToValue(state.user->rules));
    user.Set("understood", static_cast<int>(state.user->understood));
    base::ListValue rejected;
    for (uint32_t line : state.user->rejected_lines) {
      rejected.Append(static_cast<int>(line));
    }
    user.Set("rejected_lines", std::move(rejected));
    value.Set("user", std::move(user));
  }
  value.Set("rejected_version", state.rejected_version);
  return base::WriteJson(value).value_or(std::string());
}

StoredState StateFromJson(std::string_view json) {
  StoredState state;
  const std::optional<base::DictValue> value =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  // Another compiler's rules are not read: they are made again.
  if (!value || value->FindInt("format") != kStateFormat ||
      value->FindInt("compiler") != kCompilerVersion) {
    return state;
  }
  state.lists = ListsFromValue(value->FindDict("lists"));
  state.user = UserFromValue(value->FindDict("user"));
  if (const std::string* rejected = value->FindString("rejected_version")) {
    state.rejected_version = *rejected;
  }
  return state;
}

std::string UserFiltersHash(std::string_view text) {
  return Sha256Hex(
      base::StrCat({base::NumberToString(kCompilerVersion), "\n", text}));
}

ListStore::ListStore(base::FilePath dir) : dir_(std::move(dir)) {}
ListStore::ListStore(const ListStore&) = default;
ListStore& ListStore::operator=(const ListStore&) = default;
ListStore::~ListStore() = default;

StoredState ListStore::LoadState() const {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(dir_.AppendASCII("state.json"), &json,
                                         kMaxStateSize)) {
    return StoredState();
  }
  return StateFromJson(json);
}

bool ListStore::SaveState(const StoredState& state) const {
  const std::string json = StateToJson(state);
  return !json.empty() && base::CreateDirectory(dir_) &&
         base::ImportantFileWriter::WriteFileAtomically(
             dir_.AppendASCII("state.json"), json);
}

std::optional<std::string> ListStore::ReadList(
    const ListManifest::List& list) const {
  std::optional<std::string> text =
      Read(File(kListsFolder, list.sha256 + ".txt"), list.sha256,
           kMaxListSize);
  return text && text->size() == list.size ? std::move(text) : std::nullopt;
}

bool ListStore::WriteList(const ListManifest::List& list,
                          std::string_view text) const {
  return MatchesList(list, text) &&
         base::CreateDirectory(dir_.AppendASCII(kListsFolder)) &&
         base::ImportantFileWriter::WriteFileAtomically(
             File(kListsFolder, list.sha256 + ".txt"), text);
}

std::optional<std::string> ListStore::WriteRules(
    std::string_view bytes) const {
  if (bytes.empty()) {
    return std::string();
  }
  std::string sha256 = Sha256Hex(bytes);
  if (bytes.size() > kMaxRulesSize ||
      !base::CreateDirectory(dir_.AppendASCII(kRulesFolder)) ||
      !base::ImportantFileWriter::WriteFileAtomically(RulesPath(sha256),
                                                      bytes)) {
    return std::nullopt;
  }
  return sha256;
}

std::optional<std::string> ListStore::ReadRules(
    const std::string& sha256) const {
  return Read(RulesPath(sha256), sha256, kMaxRulesSize);
}

base::FilePath ListStore::RulesPath(const std::string& sha256) const {
  return File(kRulesFolder, sha256 + ".dat");
}

base::FilePath ListStore::Combine(const base::FilePath& base,
                                  const std::string& sha256,
                                  const std::string& name) const {
  const base::FilePath path = File(kCombinedFolder, name + ".dat");
  if (base::PathExists(path)) {
    return path;
  }
  std::string ruleset;
  const std::optional<std::string> added = ReadRules(sha256);
  if (!added ||
      !base::ReadFileToStringWithMaxSize(base, &ruleset, kMaxRulesSize)) {
    return base::FilePath();
  }
  // Rulesets are chunks one after the other.
  ruleset += *added;
  if (!base::CreateDirectory(path.DirName()) ||
      !base::ImportantFileWriter::WriteFileAtomically(path, ruleset)) {
    return base::FilePath();
  }
  return path;
}

void ListStore::DeleteUnused(const StoredState& state,
                             const std::string& name) const {
  std::set<base::FilePath> used = {File(kCombinedFolder, name + ".dat")};
  auto use = [&](const StoredRules& rules) {
    used.insert(RulesPath(rules.network));
    used.insert(RulesPath(rules.cosmetic));
  };
  if (state.lists) {
    use(state.lists->rules);
    for (const std::string& text : state.lists->texts) {
      used.insert(File(kListsFolder, text + ".txt"));
    }
  }
  if (state.user) {
    use(state.user->rules);
  }
  for (const char* folder : {kListsFolder, kRulesFolder, kCombinedFolder}) {
    base::FileEnumerator files(dir_.AppendASCII(folder), /*recursive=*/false,
                               base::FileEnumerator::FILES);
    for (base::FilePath path = files.Next(); !path.empty();
         path = files.Next()) {
      if (!used.contains(path)) {
        base::DeleteFile(path);
      }
    }
  }
}

base::FilePath ListStore::File(const char* folder,
                               const std::string& name) const {
  return dir_.AppendASCII(folder).AppendASCII(name);
}

std::optional<std::string> ListStore::Read(const base::FilePath& path,
                                           const std::string& sha256,
                                           size_t max_size) const {
  std::string bytes;
  if (!base::ReadFileToStringWithMaxSize(path, &bytes, max_size) ||
      Sha256Hex(bytes) != sha256) {
    return std::nullopt;
  }
  return bytes;
}

}  // namespace bro::adblock
