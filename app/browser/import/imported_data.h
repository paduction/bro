#ifndef BRO_BROWSER_IMPORT_IMPORTED_DATA_H_
#define BRO_BROWSER_IMPORT_IMPORTED_DATA_H_

#include <stddef.h>
#include <stdint.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/time/time.h"
#include "url/gurl.h"

namespace bro::importer {

// Whether another browser's file could be read.
enum class ReadStatus {
  kOk,
  kMissing,     // No such file: nothing to import.
  kDenied,      // macOS refused (Safari's, without Full Disk Access).
  kUnreadable,  // Damaged, or of a format Bro does not know.
  kLocked,      // Firefox's passwords, behind a primary password.
};

// A visit to a page.
struct ImportedVisit {
  GURL url;
  std::u16string title;
  base::Time time;
  // Over the whole life of the page, for the address bar's suggestions.
  int visit_count = 1;
  int typed_count = 0;
};

struct ImportedHistory {
  ReadStatus status = ReadStatus::kMissing;
  std::vector<ImportedVisit> visits;
};

struct ImportedLogin {
  GURL url;
  GURL action;
  // The site it is for, as Chromium names it ("https://example.com/").
  std::string signon_realm;
  std::u16string username_element;
  std::u16string username;
  std::u16string password_element;
  std::u16string password;
  // password_manager::PasswordForm::Scheme.
  int scheme = 0;
  base::Time created;
  base::Time last_used;
  base::Time password_modified;
};

struct ImportedLogins {
  ReadStatus status = ReadStatus::kMissing;
  std::vector<ImportedLogin> logins;
  // Those that are not for a web site (an app's); in a .csv, the rows with
  // something missing too.
  size_t ignored = 0;
  size_t undecrypted = 0;
};

struct ImportedCookie {
  std::string host_key;  // ".example.com" for every host of the domain.
  std::string name;
  std::string value;
  std::string path;
  base::Time expires;  // Null: for the session.
  bool secure = false;
  bool http_only = false;
  // As in Chromium's database: -1 unspecified, 0 none, 1 lax, 2 strict.
  int same_site = -1;
  // 0 low, 1 medium, 2 high.
  int priority = 1;
  // Set by a page in https.
  bool from_https = false;
};

struct ImportedCookies {
  ReadStatus status = ReadStatus::kMissing;
  std::vector<ImportedCookie> cookies;
  // The sites with a cookie that could not be decrypted.
  std::set<std::string> undecrypted_sites;
  // Left there: those a site keeps apart inside another one, and those of
  // Firefox's containers. Bro would mix them with the site's own.
  bool partitioned = false;
  bool containers = false;
};

// A search made from the address field with a shortcut ("w chats").
struct ImportedSearchEngine {
  std::u16string name;
  std::u16string keyword;
  // With "{searchTerms}" in it, as Chromium writes it.
  std::string url;
  std::string post_params;
  std::vector<std::string> encodings;
};

struct ImportedSearchEngines {
  ReadStatus status = ReadStatus::kMissing;
  std::vector<ImportedSearchEngine> engines;
};

// An address as the history takes it: http or https, without a user name or
// a password in it, not absurdly long. Empty when it is not one.
GURL HistoryUrl(const GURL& url);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_IMPORTED_DATA_H_
