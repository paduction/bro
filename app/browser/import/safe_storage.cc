#include "bro/browser/import/safe_storage.h"

#include <vector>

#include "base/check.h"
#include "base/strings/string_view_util.h"
#include "build/build_config.h"
#include "crypto/aes_cbc.h"
#include "third_party/boringssl/src/include/openssl/evp.h"
#include "third_party/boringssl/src/include/openssl/mem.h"

namespace bro::importer {

namespace {

// As components/os_crypt/async/browser/keychain_key_provider.mm, whose
// derivation only its own class may call (crypto::SubtlePassKey).
constexpr std::string_view kPrefix = "v10";
constexpr std::array<uint8_t, 9> kSalt = {'s', 'a', 'l', 't', 'y',
                                          's', 'a', 'l', 't'};
constexpr uint32_t kIterations = 1003;
constexpr std::array<uint8_t, crypto::aes_cbc::kBlockSize> kIv = {
    ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ',
    ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};

}  // namespace

SafeStorageKey::SafeStorageKey(std::string_view secret) {
  CHECK(PKCS5_PBKDF2_HMAC_SHA1(secret.data(), secret.size(), kSalt.data(),
                               kSalt.size(), kIterations, key_.size(),
                               key_.data()));
}

SafeStorageKey::SafeStorageKey(const SafeStorageKey&) = default;
SafeStorageKey& SafeStorageKey::operator=(const SafeStorageKey&) = default;

SafeStorageKey::~SafeStorageKey() {
  OPENSSL_cleanse(key_.data(), key_.size());
}

std::optional<std::string> SafeStorageKey::Decrypt(
    base::span<const uint8_t> encrypted) const {
  if (encrypted.size() <= kPrefix.size() ||
      base::as_string_view(encrypted.first(kPrefix.size())) != kPrefix) {
    return std::nullopt;
  }
  const base::span<const uint8_t> data = encrypted.subspan(kPrefix.size());
  if (data.size() % crypto::aes_cbc::kBlockSize != 0) {
    return std::nullopt;
  }
  std::optional<std::vector<uint8_t>> plain =
      crypto::aes_cbc::Decrypt(key_, kIv, data);
  if (!plain) {
    return std::nullopt;
  }
  std::string text(base::as_string_view(base::span<const uint8_t>(*plain)));
  OPENSSL_cleanse(plain->data(), plain->size());
  return text;
}

#if !BUILDFLAG(IS_MAC)
// Read on macOS only (safe_storage_mac.mm).
SafeStorageAnswer AskSafeStorageKey(const ImportSource& source) {
  return SafeStorageAnswer();
}
#endif

void Wipe(std::string& text) {
  OPENSSL_cleanse(text.data(), text.size());
  text.clear();
}

void Wipe(std::u16string& text) {
  OPENSSL_cleanse(text.data(), text.size() * sizeof(char16_t));
  text.clear();
}

}  // namespace bro::importer
