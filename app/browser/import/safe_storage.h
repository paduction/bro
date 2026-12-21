#ifndef BRO_BROWSER_IMPORT_SAFE_STORAGE_H_
#define BRO_BROWSER_IMPORT_SAFE_STORAGE_H_

#include <stdint.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"

namespace bro::importer {

struct ImportSource;

// The key with which a browser of Chrome's family encrypts its passwords and
// cookies on macOS (components/os_crypt: AES-128-CBC, "v10" before the
// data), derived from the secret it keeps in the keychain. In memory only,
// wiped when it goes; never logged nor written.
class SafeStorageKey {
 public:
  explicit SafeStorageKey(std::string_view secret);
  SafeStorageKey(const SafeStorageKey&);
  SafeStorageKey& operator=(const SafeStorageKey&);
  ~SafeStorageKey();

  // The text of `encrypted`; nullopt when it was not encrypted with this key.
  std::optional<std::string> Decrypt(base::span<const uint8_t> encrypted) const;

 private:
  std::array<uint8_t, 16> key_;
};

// What asking for a browser's key gave.
enum class KeyAnswer {
  kGiven,
  kRefused,   // The user said no, or closed macOS's window.
  kNotFound,  // The browser never saved a secret here.
};
struct SafeStorageAnswer {
  KeyAnswer answer = KeyAnswer::kNotFound;
  std::optional<SafeStorageKey> key;
};

// Asks the keychain for `source`'s secret, once: macOS shows its own window,
// where the user allows it or not. Blocks meanwhile: never on the UI thread.
// With --bro-import-root, the made-up secrets file instead of the keychain.
SafeStorageAnswer AskSafeStorageKey(const ImportSource& source);

// Wipes `text` before letting it go.
void Wipe(std::string& text);
void Wipe(std::u16string& text);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_SAFE_STORAGE_H_
