#include "bro/browser/import/nss_keys.h"

#include <optional>
#include <string>
#include <vector>

#include "base/base64.h"
#include "base/check.h"
#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_view_util.h"
#include "bro/browser/import/nss_test_data.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

using Bytes = std::vector<uint8_t>;

Bytes Hex(std::string_view text) {
  Bytes bytes;
  CHECK(base::HexStringToBytes(text, &bytes));
  return bytes;
}

Bytes Base64(std::string_view text) {
  return *base::Base64Decode(text);
}

std::string Text(const std::optional<Bytes>& bytes) {
  return bytes ? std::string(base::as_string_view(
                     base::span<const uint8_t>(*bytes)))
               : "rien";
}

class NssKeysTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(profile_.CreateUniqueTempDir()); }

  // A key4.db with the `check` of its primary password.
  void Write(const char* check, const char* triple_des, const char* aes) {
    sql::Database db{sql::DatabaseOptions(), sql::Database::Tag("Test")};
    ASSERT_TRUE(db.Open(profile_.GetPath().Append("key4.db")));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE metaData(id PRIMARY KEY UNIQUE, item1, item2)"));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE nssPrivate(id PRIMARY KEY UNIQUE, a0, a11, a102)"));
    sql::Statement password(db.GetUniqueStatement(
        "INSERT INTO metaData VALUES ('password', ?, ?)"));
    password.BindBlob(0, Hex(nss_test::kSalt));
    password.BindBlob(1, Hex(check));
    ASSERT_TRUE(password.Run());
    auto add = [&](int id, const char* key, const char* key_id) {
      sql::Statement insert(
          db.GetUniqueStatement("INSERT INTO nssPrivate VALUES (?, '', ?, ?)"));
      insert.BindInt(0, id);
      insert.BindBlob(1, Hex(key));
      insert.BindBlob(2, Hex(key_id));
      ASSERT_TRUE(insert.Run());
    };
    add(1, triple_des, nss_test::kTripleDesId);
    if (aes) {
      add(2, aes, nss_test::kAesId);
    }
    // A certificate's key has no value there.
    ASSERT_TRUE(db.Execute("INSERT INTO nssPrivate VALUES (3, '', NULL, 'x')"));
  }

  base::ScopedTempDir profile_;
};

TEST_F(NssKeysTest, EmptyPrimaryPassword) {
  const Bytes salt = Hex(nss_test::kSalt);
  EXPECT_EQ("password-check", Text(DecryptWithEmptyPrimaryPassword(
                                  Hex(nss_test::kCheck), salt)));
  EXPECT_EQ("password-check", Text(DecryptWithEmptyPrimaryPassword(
                                  Hex(nss_test::kOldCheck), salt)));
  EXPECT_EQ(Hex(nss_test::kTripleDesKey),
            DecryptWithEmptyPrimaryPassword(Hex(nss_test::kWrappedTripleDes),
                                            salt));
  EXPECT_NE("password-check", Text(DecryptWithEmptyPrimaryPassword(
                                  Hex(nss_test::kLockedCheck), salt)));
  EXPECT_NE("password-check", Text(DecryptWithEmptyPrimaryPassword(
                                  Hex(nss_test::kCheck), Hex("00"))));
}

// Cut anywhere, or with any of its bytes changed: no crash, and never read
// beyond its end.
TEST_F(NssKeysTest, DamagedData) {
  const Bytes salt = Hex(nss_test::kSalt);
  for (const char* good : {nss_test::kOldCheck, nss_test::kOldWrappedTripleDes}) {
    const Bytes data = Hex(good);
    for (size_t size = 0; size < data.size(); ++size) {
      EXPECT_FALSE(DecryptWithEmptyPrimaryPassword(
          base::span(data).first(size), salt));
    }
    for (size_t i = 0; i < data.size(); ++i) {
      Bytes changed = data;
      changed[i] ^= 0xFF;
      DecryptWithEmptyPrimaryPassword(changed, salt);
    }
  }
  // Cut short, PBES2 is refused before its 10,000 rounds.
  const Bytes data = Hex(nss_test::kCheck);
  for (size_t size = 0; size < data.size(); ++size) {
    EXPECT_FALSE(
        DecryptWithEmptyPrimaryPassword(base::span(data).first(size), salt));
  }
}

TEST_F(NssKeysTest, TextsOfBothKeys) {
  Write(nss_test::kCheck, nss_test::kWrappedTripleDes, nss_test::kWrappedAes);
  NssKeys keys;
  ASSERT_EQ(ReadStatus::kOk, keys.Open(profile_.GetPath()));
  EXPECT_EQ("motdepasse-é", keys.Decrypt(Base64(nss_test::kAesText)));
  EXPECT_EQ("motdepasse-é", keys.Decrypt(Base64(nss_test::kTripleDesText)));
  const Bytes text = Base64(nss_test::kAesText);
  for (size_t size = 0; size < text.size(); ++size) {
    EXPECT_FALSE(keys.Decrypt(base::span(text).first(size)));
  }
}

TEST_F(NssKeysTest, OldProfile) {
  Write(nss_test::kOldCheck, nss_test::kOldWrappedTripleDes, nullptr);
  NssKeys keys;
  ASSERT_EQ(ReadStatus::kOk, keys.Open(profile_.GetPath()));
  EXPECT_EQ("motdepasse-é", keys.Decrypt(Base64(nss_test::kTripleDesText)));
  // Of a key this profile does not have.
  EXPECT_FALSE(keys.Decrypt(Base64(nss_test::kAesText)));
}

TEST_F(NssKeysTest, PrimaryPassword) {
  Write(nss_test::kLockedCheck, nss_test::kWrappedTripleDes, nullptr);
  NssKeys keys;
  EXPECT_EQ(ReadStatus::kLocked, keys.Open(profile_.GetPath()));
  EXPECT_FALSE(keys.Decrypt(Base64(nss_test::kTripleDesText)));
}

TEST_F(NssKeysTest, NotAKeyDatabase) {
  NssKeys keys;
  EXPECT_EQ(ReadStatus::kMissing, keys.Open(profile_.GetPath()));
  ASSERT_TRUE(base::WriteFile(profile_.GetPath().Append("key4.db"),
                              std::string(5000, 'x')));
  EXPECT_EQ(ReadStatus::kUnreadable, keys.Open(profile_.GetPath()));
}

TEST_F(NssKeysTest, AnotherWayOfEncrypting) {
  // Not taken for a primary password.
  Write("3003020100", nss_test::kWrappedTripleDes, nullptr);
  NssKeys keys;
  EXPECT_EQ(ReadStatus::kUnreadable, keys.Open(profile_.GetPath()));
}

}  // namespace
}  // namespace bro::importer
