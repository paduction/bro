#ifndef BRO_BROWSER_IMPORT_NSS_KEYS_H_
#define BRO_BROWSER_IMPORT_NSS_KEYS_H_

#include <stdint.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "bro/browser/import/imported_data.h"

namespace bro::importer {

// The keys with which Firefox and Zen encrypt their passwords: in the
// profile's key4.db, a database of NSS, themselves encrypted with the primary
// password, which is empty unless the user chose one. In memory only, wiped
// when they go; never logged nor written. Blocking; nothing is written.
class NssKeys {
 public:
  NssKeys();
  NssKeys(const NssKeys&) = delete;
  NssKeys& operator=(const NssKeys&) = delete;
  ~NssKeys();

  // kLocked: the user chose a primary password (Bro does not ask for it).
  ReadStatus Open(const base::FilePath& profile);

  // The text of a user name or a password of logins.json, once its base64 is
  // undone; nullopt when it was not encrypted with these keys.
  std::optional<std::string> Decrypt(base::span<const uint8_t> encrypted) const;

 private:
  // A key and its id, which what it encrypts names.
  std::vector<std::pair<std::vector<uint8_t>, std::vector<uint8_t>>> keys_;
};

// What NSS encrypted with the empty primary password: `der` says how (PBES2
// with AES-256-CBC; before Firefox 72, PKCS #12's way with 3DES-CBC). Also
// nullopt with another primary password, most of the time: the caller checks
// what comes out.
std::optional<std::vector<uint8_t>> DecryptWithEmptyPrimaryPassword(
    base::span<const uint8_t> der,
    base::span<const uint8_t> global_salt);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_NSS_KEYS_H_
