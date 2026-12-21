#ifndef BRO_BROWSER_IMPORT_DATABASE_COPY_H_
#define BRO_BROWSER_IMPORT_DATABASE_COPY_H_

#include <initializer_list>
#include <memory>

#include "base/files/scoped_temp_dir.h"
#include "base/strings/cstring_view.h"
#include "bro/browser/import/imported_data.h"
#include "sql/database.h"

namespace base {
class FilePath;
}

namespace bro::importer {

// Another browser's SQLite database, read in a copy: the browser may be open
// and hold the original. The copy (with its journal) is in a folder of its
// own that only the user can open, deleted with this object. Passwords and
// cookies are still encrypted in it. Blocking; one sequence.
class DatabaseCopy {
 public:
  DatabaseCopy();
  DatabaseCopy(const DatabaseCopy&) = delete;
  DatabaseCopy& operator=(const DatabaseCopy&) = delete;
  ~DatabaseCopy();

  ReadStatus Open(const base::FilePath& file);
  // Once open.
  sql::Database& db() { return *db_; }
  // Whether `table` has these columns.
  bool Has(base::cstring_view table,
           std::initializer_list<base::cstring_view> columns);

 private:
  base::ScopedTempDir folder_;
  // Closed before its folder goes.
  std::unique_ptr<sql::Database> db_;
};

// Deletes the copies an import cut short (Bro quit or crashed) left behind.
void DeleteOldDatabaseCopies();

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_DATABASE_COPY_H_
