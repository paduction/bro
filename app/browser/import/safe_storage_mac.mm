#include "bro/browser/import/safe_storage.h"

#include <optional>
#include <vector>

#import <Security/Security.h>

#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/string_view_util.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "bro/browser/import/import_source.h"
#include "bro/browser/spaces/import_root.h"
#include "crypto/apple/keychain_v2.h"
#include "third_party/boringssl/src/include/openssl/mem.h"

namespace bro::importer {

namespace {

// DIR/keychain.json: {"Chrome Safe Storage": "a made-up secret"}; null for
// one the user would refuse.
SafeStorageAnswer AskFakeKeychain(const ImportSource& source) {
  SafeStorageAnswer result;
  std::string json;
  if (!base::ReadFileToString(spaces::ImportHome().Append("keychain.json"),
                              &json)) {
    return result;
  }
  std::optional<base::DictValue> items = base::JSONReader::ReadDict(json, 0);
  const base::Value* secret =
      items ? items->Find(source.keychain_service) : nullptr;
  if (!secret) {
    return result;
  }
  if (!secret->is_string()) {
    result.answer = KeyAnswer::kRefused;
    return result;
  }
  result.answer = KeyAnswer::kGiven;
  result.key.emplace(secret->GetString());
  return result;
}

}  // namespace

SafeStorageAnswer AskSafeStorageKey(const ImportSource& source) {
  SafeStorageAnswer result;
  if (source.keychain_service.empty()) {
    return result;
  }
  if (spaces::IsImportRootFake()) {
    return AskFakeKeychain(source);
  }
  base::expected<std::vector<uint8_t>, OSStatus> secret =
      crypto::apple::KeychainV2::GetInstance().FindGenericPassword(
          source.keychain_service, source.keychain_account);
  if (!secret.has_value()) {
    result.answer = secret.error() == errSecItemNotFound
                        ? KeyAnswer::kNotFound
                        : KeyAnswer::kRefused;
    return result;
  }
  result.answer = KeyAnswer::kGiven;
  result.key.emplace(
      base::as_string_view(base::span<const uint8_t>(*secret)));
  OPENSSL_cleanse(secret->data(), secret->size());
  return result;
}

}  // namespace bro::importer
