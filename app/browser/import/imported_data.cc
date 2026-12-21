#include "bro/browser/import/imported_data.h"

namespace bro::importer {

GURL HistoryUrl(const GURL& url) {
  // A longer one is data more than an address.
  constexpr size_t kMaxLength = 8 * 1024;
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() ||
      url.spec().size() > kMaxLength) {
    return GURL();
  }
  if (!url.has_username() && !url.has_password()) {
    return url;
  }
  GURL::Replacements plain;
  plain.ClearUsername();
  plain.ClearPassword();
  return url.ReplaceComponents(plain);
}

}  // namespace bro::importer
