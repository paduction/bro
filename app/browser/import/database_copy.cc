#include "bro/browser/import/database_copy.h"

#include <stdint.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/time/time.h"

namespace bro::importer {

namespace {

constexpr char kFolderPrefix[] = "bro-import-";
constexpr int kAttempts = 4;

// What the browser has not written into the database itself yet.
constexpr const char* kJournals[] = {"-wal", "-journal"};

// The size and date of a database and its journals; -1 for a missing one.
using Stamps = std::vector<std::pair<int64_t, base::Time>>;

Stamps StampsOf(const base::FilePath& file) {
  Stamps stamps;
  auto add = [&](const base::FilePath& path) {
    base::File::Info info;
    if (base::GetFileInfo(path, &info)) {
      stamps.emplace_back(info.size, info.last_modified);
    } else {
      stamps.emplace_back(-1, base::Time());
    }
  };
  add(file);
  for (const char* suffix : kJournals) {
    add(base::FilePath(file.value() + suffix));
  }
  return stamps;
}

bool CopyWithJournal(const base::FilePath& file, const base::FilePath& copy) {
  if (!base::CopyFile(file, copy)) {
    return false;
  }
  for (const char* suffix : kJournals) {
    const base::FilePath journal(file.value() + suffix);
    const base::FilePath journal_copy(copy.value() + suffix);
    // An earlier attempt's would be taken for this one's.
    base::DeleteFile(journal_copy);
    if (base::PathExists(journal) && !base::CopyFile(journal, journal_copy)) {
      return false;
    }
  }
  return true;
}

}  // namespace

DatabaseCopy::DatabaseCopy() = default;
DatabaseCopy::~DatabaseCopy() = default;

ReadStatus DatabaseCopy::Open(const base::FilePath& file) {
  {
    base::File original(file, base::File::FLAG_OPEN | base::File::FLAG_READ);
    if (!original.IsValid()) {
      switch (original.error_details()) {
        case base::File::FILE_ERROR_NOT_FOUND:
          return ReadStatus::kMissing;
        case base::File::FILE_ERROR_ACCESS_DENIED:
          return ReadStatus::kDenied;
        default:
          return ReadStatus::kUnreadable;
      }
    }
  }
  if (!folder_.CreateUniqueTempDir(kFolderPrefix)) {
    return ReadStatus::kUnreadable;
  }
  const base::FilePath copy = folder_.GetPath().Append("copy");
  // The browser may write meanwhile: a database and a journal of two moments
  // do not go together. Then again, a few times; what SQLite makes of the
  // last one is better than nothing.
  bool copied = false;
  for (int attempt = 0; attempt < kAttempts; ++attempt) {
    const Stamps before = StampsOf(file);
    copied = CopyWithJournal(file, copy);
    if (copied && StampsOf(file) == before) {
      break;
    }
  }
  if (!copied) {
    return ReadStatus::kUnreadable;
  }
  // Written to, unlike the original: SQLite takes the journal in.
  db_ = std::make_unique<sql::Database>(sql::DatabaseOptions(),
                                        sql::Database::Tag("FirefoxImporter"));
  return db_->Open(copy) ? ReadStatus::kOk : ReadStatus::kUnreadable;
}

bool DatabaseCopy::Has(base::cstring_view table,
                       std::initializer_list<base::cstring_view> columns) {
  // Case aside, as SQLite (DoesTableExist() is not).
  return std::ranges::all_of(columns, [&](base::cstring_view column) {
    return db_->DoesColumnExist(table, column);
  });
}

void DeleteOldDatabaseCopies() {
  base::FilePath temp;
  if (!base::GetTempDir(&temp)) {
    return;
  }
  base::FileEnumerator folders(temp, /*recursive=*/false,
                               base::FileEnumerator::DIRECTORIES,
                               std::string(kFolderPrefix) + "*");
  // A recent one can be another Bro's, importing now.
  const base::Time old = base::Time::Now() - base::Hours(1);
  for (base::FilePath folder = folders.Next(); !folder.empty();
       folder = folders.Next()) {
    if (folders.GetInfo().GetLastModifiedTime() < old) {
      base::DeletePathRecursively(folder);
    }
  }
}

}  // namespace bro::importer
