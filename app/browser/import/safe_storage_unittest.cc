#include "bro/browser/import/safe_storage.h"

#include <vector>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/scoped_command_line.h"
#include "bro/browser/import/import_source.h"
#include "bro/browser/spaces/import_root.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

// "mot de passe é" encrypted by openssl (not by this code) with the key of
// the secret "secret-de-test", after "v10".
constexpr char kEncrypted[] = "763130b922b6727f3ae6db2fe0a378fcefd6b7";

std::vector<uint8_t> Encrypted() {
  std::vector<uint8_t> bytes;
  CHECK(base::HexStringToBytes(kEncrypted, &bytes));
  return bytes;
}

TEST(SafeStorageTest, DecryptsWhatChromeEncrypts) {
  const SafeStorageKey key("secret-de-test");
  EXPECT_EQ("mot de passe é", key.Decrypt(Encrypted()));
}

TEST(SafeStorageTest, RefusesTheRest) {
  const SafeStorageKey key("secret-de-test");
  EXPECT_NE("mot de passe é", SafeStorageKey("autre").Decrypt(Encrypted()));
  EXPECT_FALSE(key.Decrypt({}));
  // Without its version, cut short, or of another version.
  std::vector<uint8_t> bytes = Encrypted();
  EXPECT_FALSE(key.Decrypt(base::span(bytes).subspan(3u)));
  EXPECT_FALSE(key.Decrypt(base::span(bytes).first(3u)));
  EXPECT_FALSE(key.Decrypt(base::span(bytes).first(bytes.size() - 1)));
  bytes[2] = '1';
  EXPECT_FALSE(key.Decrypt(bytes));
}

TEST(SafeStorageTest, WipesText) {
  std::string text = "secret";
  Wipe(text);
  EXPECT_TRUE(text.empty());
}

// With a made-up home, the keychain is a file.
TEST(SafeStorageTest, MadeUpKeychain) {
  base::ScopedTempDir home;
  ASSERT_TRUE(home.CreateUniqueTempDir());
  ASSERT_TRUE(base::WriteFile(
      home.GetPath().Append("keychain.json"),
      R"({"Chrome Safe Storage": "secret-de-test",
          "Brave Safe Storage": null})"));
  base::test::ScopedCommandLine command_line;
  command_line.GetProcessCommandLine()->AppendSwitchPath(
      spaces::kImportRootSwitch, home.GetPath());

  ImportSource source;
  source.keychain_service = "Chrome Safe Storage";
  SafeStorageAnswer answer = AskSafeStorageKey(source);
  EXPECT_EQ(KeyAnswer::kGiven, answer.answer);
  ASSERT_TRUE(answer.key);
  EXPECT_EQ("mot de passe é", answer.key->Decrypt(Encrypted()));

  source.keychain_service = "Brave Safe Storage";
  EXPECT_EQ(KeyAnswer::kRefused, AskSafeStorageKey(source).answer);
  source.keychain_service = "Opera Safe Storage";
  EXPECT_EQ(KeyAnswer::kNotFound, AskSafeStorageKey(source).answer);
}

}  // namespace
}  // namespace bro::importer
