#include "bro/browser/import/safari_data.h"

#include <stdint.h>

#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "bro/browser/import/database_copy.h"
#include "bro/browser/import/safe_storage.h"
#include "components/password_manager/core/browser/import/csv_password.h"
#include "components/password_manager/core/browser/import/csv_password_sequence.h"
#include "sql/statement.h"
#include "third_party/zlib/google/zip_reader.h"

namespace bro::importer {

namespace {

constexpr int kMaxVisits = 200000;
constexpr size_t kMaxBookmarks = 20000;
constexpr size_t kMaxDepth = 32;
constexpr uint64_t kMaxFileSize = 256 * 1024 * 1024;
// An archive of Safari's has a handful of files.
constexpr int kMaxFiles = 100;

// Puts an exported file's text where it goes. By its kind, not its name,
// which is in the Mac's language ("Signets.html").
void Sort(const base::FilePath& name, std::string text, ExportedFiles& files) {
  if (name.MatchesExtension(".html") || name.MatchesExtension(".htm")) {
    if (files.bookmarks_html.empty()) {
      files.bookmarks_html = std::move(text);
    }
  } else if (name.MatchesExtension(".csv")) {
    if (files.passwords_csv.empty()) {
      files.passwords_csv = std::move(text);
    }
  } else if (name.MatchesExtension(".json")) {
    // The archive has others (payment cards, extensions): never kept.
    if (files.history_json.empty() &&
        text.find("\"history\"") != std::string::npos) {
      files.history_json = std::move(text);
    } else {
      Wipe(text);
    }
  }
}

bool IsWanted(const base::FilePath& name) {
  // macOS adds "__MACOSX/._…" copies to archives.
  return !name.BaseName().value().starts_with('.') &&
         (name.MatchesExtension(".html") || name.MatchesExtension(".htm") ||
          name.MatchesExtension(".csv") || name.MatchesExtension(".json"));
}

// The value of `name` in a tag's inside ("A HREF=\"…\" ID=…"); tags are
// written by programs, with their values in quotes.
std::string_view Attribute(std::string_view tag, std::string_view name) {
  size_t i = 0;
  while (i < tag.size()) {
    const size_t equals = tag.find("=\"", i);
    if (equals == std::string_view::npos) {
      return std::string_view();
    }
    const size_t start = equals + 2;
    const size_t end = tag.find('"', start);
    if (end == std::string_view::npos) {
      return std::string_view();
    }
    size_t key = equals;
    while (key > i && !base::IsAsciiWhitespace(tag[key - 1])) {
      --key;
    }
    if (base::EqualsCaseInsensitiveASCII(tag.substr(key, equals - key),
                                         name)) {
      return tag.substr(start, end - start);
    }
    i = end + 1;
  }
  return std::string_view();
}

std::string Unescaped(std::string_view html) {
  return base::UTF16ToUTF8(base::TrimWhitespace(
      base::UnescapeForHTML(base::UTF8ToUTF16(html)), base::TRIM_ALL));
}

}  // namespace

ExportedFiles::ExportedFiles() = default;
ExportedFiles::ExportedFiles(ExportedFiles&&) = default;
ExportedFiles& ExportedFiles::operator=(ExportedFiles&&) = default;
ExportedFiles::~ExportedFiles() {
  Wipe(passwords_csv);
}

ImportedHistory ReadSafariHistory(const base::FilePath& folder,
                                  base::Time since) {
  ImportedHistory result;
  DatabaseCopy copy;
  result.status = copy.Open(folder.Append("History.db"));
  if (result.status != ReadStatus::kOk) {
    return result;
  }
  if (!copy.Has("history_items", {"id", "url", "visit_count"}) ||
      !copy.Has("history_visits", {"history_item", "visit_time", "title"})) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  // Seconds since 2001, as Apple counts.
  const char* loaded = copy.Has("history_visits", {"load_successful"})
                           ? "AND v.load_successful != 0 "
                           : "";
  sql::Statement row(copy.db().GetUniqueStatement(base::StrCat(
      {"SELECT i.url, v.title, v.visit_time, i.visit_count "
       "FROM history_visits v JOIN history_items i ON v.history_item = i.id "
       "WHERE v.visit_time >= ? ",
       loaded, "ORDER BY v.visit_time DESC LIMIT ?"})));
  row.BindDouble(0, since.ToCFAbsoluteTime());
  row.BindInt(1, kMaxVisits);
  while (row.Step()) {
    GURL url = HistoryUrl(GURL(row.ColumnStringView(0)));
    if (!url.is_empty()) {
      result.visits.push_back(
          {std::move(url), row.ColumnString16(1),
           base::Time::FromCFAbsoluteTime(row.ColumnDouble(2)),
           std::max(1, row.ColumnInt(3)), 0});
    }
  }
  if (!row.Succeeded() && result.visits.empty()) {
    result.status = ReadStatus::kUnreadable;
  }
  return result;
}

ExportedFiles ReadExportedFiles(const base::FilePath& path) {
  ExportedFiles files;
  if (!base::PathExists(path)) {
    return files;
  }
  files.status = ReadStatus::kUnreadable;
  auto add_file = [&files](const base::FilePath& file) {
    std::string text;
    if (base::ReadFileToStringWithMaxSize(file, &text, kMaxFileSize)) {
      Sort(file.BaseName(), std::move(text), files);
    }
  };
  if (base::DirectoryExists(path)) {
    base::FileEnumerator names(path, /*recursive=*/false,
                               base::FileEnumerator::FILES);
    int left = kMaxFiles;
    for (base::FilePath file = names.Next(); !file.empty() && left-- > 0;
         file = names.Next()) {
      if (IsWanted(file)) {
        add_file(file);
      }
    }
  } else if (path.MatchesExtension(".zip")) {
    zip::ZipReader zip;
    if (!zip.Open(path)) {
      return files;
    }
    int left = kMaxFiles;
    while (const zip::ZipReader::Entry* entry = zip.Next()) {
      if (left-- <= 0) {
        break;
      }
      if (entry->is_directory || entry->is_encrypted ||
          !IsWanted(entry->path)) {
        continue;
      }
      const base::FilePath name = entry->path.BaseName();
      std::string text;
      if (zip.ExtractCurrentEntryToString(kMaxFileSize, &text)) {
        Sort(name, std::move(text), files);
      }
    }
  } else {
    add_file(path);
  }
  if (!files.bookmarks_html.empty() || !files.history_json.empty() ||
      !files.passwords_csv.empty()) {
    files.status = ReadStatus::kOk;
  }
  return files;
}

ImportedBookmarks ParseBookmarksHtml(std::string_view html) {
  ImportedBookmarks result;
  result.status = ReadStatus::kUnreadable;
  if (!base::IsStringUTF8(html)) {
    return result;
  }
  // <DL> opens the list of the folder whose <H3> came just before (the first
  // one is the document's), </DL> closes it.
  struct Open {
    spaces::PinnedEntry folder;
    bool skipped = false;
  };
  std::vector<Open> open;
  std::optional<Open> next;
  size_t sites = 0;
  auto close = [&] {
    Open last = std::move(open.back());
    open.pop_back();
    if (last.skipped || last.folder.children.empty()) {
      return;
    }
    spaces::PinnedTree& parent =
        open.empty() ? result.tree : open.back().folder.children;
    if (last.folder.title.empty()) {
      // The document's own list.
      std::ranges::move(last.folder.children, std::back_inserter(parent));
    } else {
      parent.push_back(std::move(last.folder));
    }
  };
  size_t i = 0;
  while ((i = html.find('<', i)) != std::string_view::npos) {
    if (html.substr(i).starts_with("<!--")) {
      const size_t end = html.find("-->", i);
      if (end == std::string_view::npos) {
        break;
      }
      i = end + 3;
      continue;
    }
    const size_t end = html.find('>', i);
    if (end == std::string_view::npos) {
      break;
    }
    const std::string_view tag = html.substr(i + 1, end - i - 1);
    const std::string_view name = tag.substr(
        0, std::min(tag.size(), tag.find_first_of(" \t\r\n")));
    i = end + 1;
    const bool site = base::EqualsCaseInsensitiveASCII(name, "a");
    if (site || base::EqualsCaseInsensitiveASCII(name, "h3")) {
      // Its text goes up to the next tag.
      const size_t text_end = std::min(html.find('<', i), html.size());
      std::string title = Unescaped(html.substr(i, text_end - i));
      i = text_end;
      if (!site) {
        next.emplace();
        next->skipped = Attribute(tag, "id") == "com.apple.ReadingList";
        next->folder = spaces::PinnedEntry::Folder(std::move(title));
        next->folder.expanded = false;
        continue;
      }
      const GURL url(Unescaped(Attribute(tag, "href")));
      if (url.is_valid() && url.SchemeIsHTTPOrHTTPS() &&
          sites < kMaxBookmarks) {
        ++sites;
        spaces::PinnedTree& into =
            open.empty() ? result.tree : open.back().folder.children;
        into.push_back(spaces::PinnedEntry::Site(
            title.empty() ? url.GetHost() : std::move(title), url.spec()));
      }
    } else if (base::EqualsCaseInsensitiveASCII(name, "dl")) {
      if (open.size() >= kMaxDepth) {
        // Not someone's bookmarks.
        result.tree.clear();
        return result;
      }
      if (!next) {
        next.emplace();
        next->folder = spaces::PinnedEntry::Folder(std::string());
      }
      open.push_back(*std::move(next));
      next.reset();
    } else if (base::EqualsCaseInsensitiveASCII(name, "/dl") &&
               !open.empty()) {
      close();
    }
  }
  // Cut short: what was read stays.
  while (!open.empty()) {
    close();
  }
  if (!result.tree.empty()) {
    result.status = ReadStatus::kOk;
  }
  return result;
}

ImportedHistory ParseSafariHistoryJson(std::string_view json,
                                       base::Time since) {
  ImportedHistory result;
  std::optional<base::DictValue> root = base::JSONReader::ReadDict(json, 0);
  const base::ListValue* pages = root ? root->FindList("history") : nullptr;
  if (!pages) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  result.status = ReadStatus::kOk;
  for (const base::Value& value : *pages) {
    const base::DictValue* page = value.GetIfDict();
    const std::string* address = page ? page->FindString("url") : nullptr;
    const std::optional<double> time =
        page ? page->FindDouble("time_usec") : std::nullopt;
    if (!address || !time) {
      continue;
    }
    GURL url = HistoryUrl(GURL(*address));
    const base::Time visited =
        base::Time::UnixEpoch() + base::Microseconds(*time);
    if (url.is_empty() || visited < since) {
      continue;
    }
    const std::string* title = page->FindString("title");
    result.visits.push_back(
        {std::move(url), title ? base::UTF8ToUTF16(*title) : std::u16string(),
         visited, std::max(1, page->FindInt("visit_count").value_or(1)), 0});
  }
  std::ranges::stable_sort(result.visits, std::ranges::greater(),
                           &ImportedVisit::time);
  return result;
}

ImportedLogins ParsePasswordsCsv(std::string_view csv) {
  ImportedLogins result;
  base::expected<password_manager::CSVPasswordSequence,
                 password_manager::CSVPassword::Status>
      rows = password_manager::CSVPasswordSequence::Create(csv);
  if (!rows.has_value()) {
    result.status = ReadStatus::kUnreadable;
    return result;
  }
  result.status = ReadStatus::kOk;
  while (std::optional<password_manager::CSVPassword> row =
             rows->NextPassword()) {
    if (row->GetParseStatus() != password_manager::CSVPassword::Status::kOK ||
        !row->GetURL().has_value() ||
        !row->GetURL()->SchemeIsHTTPOrHTTPS() || row->GetPassword().empty() ||
        !base::IsStringUTF8(row->GetPassword()) ||
        !base::IsStringUTF8(row->GetUsername())) {
      ++result.ignored;
      continue;
    }
    ImportedLogin login;
    login.url = *row->GetURL();
    // As password_manager_util::GetSignonRealm().
    login.signon_realm = login.url.DeprecatedGetOriginAsURL().spec();
    login.username = base::UTF8ToUTF16(row->GetUsername());
    login.password = base::UTF8ToUTF16(row->GetPassword());
    login.created = base::Time::Now();
    login.password_modified = login.created;
    result.logins.push_back(std::move(login));
  }
  return result;
}

}  // namespace bro::importer
