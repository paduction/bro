#include "bro/browser/import/nss_keys.h"

#include <algorithm>
#include <array>
#include <string_view>

#include "base/containers/extend.h"
#include "base/strings/string_view_util.h"
#include "bro/browser/import/database_copy.h"
#include "crypto/hash.h"
#include "crypto/hmac.h"
#include "sql/statement.h"
#include "third_party/boringssl/src/include/openssl/bytestring.h"
#include "third_party/boringssl/src/include/openssl/cipher.h"
#include "third_party/boringssl/src/include/openssl/evp.h"
#include "third_party/boringssl/src/include/openssl/mem.h"

namespace bro::importer {

namespace {

using Bytes = std::vector<uint8_t>;

// Object identifiers, as DER writes their content.
// pbeWithSha1AndTripleDES-CBC, 1.2.840.113549.1.12.5.1.3.
constexpr uint8_t kPbeSha1TripleDes[] = {0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d,
                                         0x01, 0x0c, 0x05, 0x01, 0x03};
// PBES2, 1.2.840.113549.1.5.13.
constexpr uint8_t kPbes2[] = {0x2a, 0x86, 0x48, 0x86, 0xf7,
                              0x0d, 0x01, 0x05, 0x0d};
// PBKDF2, 1.2.840.113549.1.5.12.
constexpr uint8_t kPbkdf2[] = {0x2a, 0x86, 0x48, 0x86, 0xf7,
                               0x0d, 0x01, 0x05, 0x0c};
// hmacWithSHA256, 1.2.840.113549.2.9.
constexpr uint8_t kHmacSha256[] = {0x2a, 0x86, 0x48, 0x86,
                                   0xf7, 0x0d, 0x02, 0x09};
// aes256-CBC, 2.16.840.1.101.3.4.1.42.
constexpr uint8_t kAes256Cbc[] = {0x60, 0x86, 0x48, 0x01, 0x65,
                                  0x03, 0x04, 0x01, 0x2a};
// des-ede3-cbc, 1.2.840.113549.3.7.
constexpr uint8_t kTripleDesCbc[] = {0x2a, 0x86, 0x48, 0x86,
                                     0xf7, 0x0d, 0x03, 0x07};

constexpr size_t kTripleDesKeySize = 24;
constexpr size_t kTripleDesBlockSize = 8;
constexpr size_t kAesKeySize = 32;
constexpr size_t kAesBlockSize = 16;

// NSS does 10,000; a made-up file must not keep Bro busy for hours.
constexpr uint64_t kMaxIterations = 10'000'000;
// A profile has one or two keys for its passwords, and those of the user's
// certificates.
constexpr int kMaxKeys = 1000;

// What NSS encrypts to recognize the primary password.
constexpr std::string_view kPasswordCheck = "password-check";

void Wipe(Bytes& bytes) {
  OPENSSL_cleanse(bytes.data(), bytes.size());
  bytes.clear();
}

base::span<const uint8_t> Span(const CBS& cbs) {
  return static_cast<bssl::Span<const uint8_t>>(cbs);
}

// DER, one element after the other. Once something is not as expected, the
// rest is empty, and Ok() false.
class Der {
 public:
  explicit Der(base::span<const uint8_t> data) : rest_(data) {}

  Der Sequence() { return Der(Element(CBS_ASN1_SEQUENCE), ok_); }
  base::span<const uint8_t> ObjectId() { return Element(CBS_ASN1_OBJECT); }
  base::span<const uint8_t> Octets() { return Element(CBS_ASN1_OCTETSTRING); }
  uint64_t Integer() {
    uint64_t value = 0;
    ok_ = ok_ && CBS_get_asn1_uint64(&rest_, &value);
    return ok_ ? value : 0;
  }
  bool NextIsInteger() const {
    return ok_ && CBS_peek_asn1_tag(&rest_, CBS_ASN1_INTEGER);
  }
  bool Ok() const { return ok_; }

 private:
  Der(base::span<const uint8_t> data, bool ok) : rest_(data), ok_(ok) {}

  base::span<const uint8_t> Element(CBS_ASN1_TAG tag) {
    CBS content;
    CBS_init(&content, nullptr, 0);
    ok_ = ok_ && CBS_get_asn1(&rest_, &content, tag);
    return ok_ ? Span(content) : base::span<const uint8_t>();
  }

  CBS rest_;
  bool ok_ = true;
};

bool Is(base::span<const uint8_t> id, base::span<const uint8_t> expected) {
  return std::ranges::equal(id, expected);
}

// `data` decrypted, its padding checked and taken off.
std::optional<Bytes> DecryptCbc(const EVP_CIPHER* cipher,
                                base::span<const uint8_t> key,
                                base::span<const uint8_t> iv,
                                base::span<const uint8_t> data) {
  if (key.size() != EVP_CIPHER_key_length(cipher) ||
      iv.size() != EVP_CIPHER_iv_length(cipher) || data.empty() ||
      data.size() % EVP_CIPHER_block_size(cipher) != 0) {
    return std::nullopt;
  }
  bssl::ScopedEVP_CIPHER_CTX context;
  Bytes plain(data.size());
  size_t size = 0;
  size_t last = 0;
  if (!EVP_DecryptInit_ex(context.get(), cipher, nullptr, key.data(),
                          iv.data()) ||
      !EVP_DecryptUpdate_ex(context.get(), plain.data(), &size, plain.size(),
                            data.data(), data.size())) {
    Wipe(plain);
    return std::nullopt;
  }
  const base::span<uint8_t> end = base::span(plain).subspan(size);
  if (!EVP_DecryptFinal_ex2(context.get(), end.data(), &last, end.size())) {
    Wipe(plain);
    return std::nullopt;
  }
  plain.resize(size + last);
  return plain;
}

// The primary password (empty) and the profile's salt, hashed together.
Bytes HashedPassword(base::span<const uint8_t> global_salt) {
  return crypto::hash::Hash(crypto::hash::kSha1, global_salt);
}

// NSS's own way (nsspkcs5.c), near PKCS #12's: the key and the IV come from
// three HMAC of the salt.
std::optional<Bytes> DecryptPbeSha1TripleDes(
    Der parameters,
    base::span<const uint8_t> data,
    base::span<const uint8_t> global_salt) {
  const base::span<const uint8_t> salt = parameters.Octets();
  if (!parameters.Ok()) {
    return std::nullopt;
  }
  Bytes secret = HashedPassword(global_salt);
  base::Extend(secret, salt);
  Bytes hashed = crypto::hash::Hash(crypto::hash::kSha1, secret);
  Bytes padded(salt.begin(), salt.end());
  padded.resize(std::max(padded.size(), crypto::hash::kSha1Size));
  Bytes first_text = padded;
  base::Extend(first_text, salt);
  const auto first = crypto::hmac::SignSha1(hashed, first_text);
  Bytes second_text;
  base::Extend(second_text, crypto::hmac::SignSha1(hashed, padded));
  base::Extend(second_text, salt);
  const auto second = crypto::hmac::SignSha1(hashed, second_text);
  Bytes derived;
  base::Extend(derived, first);
  base::Extend(derived, second);
  const base::span<const uint8_t> all(derived);
  std::optional<Bytes> plain =
      DecryptCbc(EVP_des_ede3_cbc(), all.first(kTripleDesKeySize),
                 all.last(kTripleDesBlockSize), data);
  Wipe(secret);
  Wipe(hashed);
  Wipe(second_text);
  Wipe(derived);
  return plain;
}

std::optional<Bytes> DecryptPbes2(Der parameters,
                                  base::span<const uint8_t> data,
                                  base::span<const uint8_t> global_salt) {
  Der derivation = parameters.Sequence();
  Der encryption = parameters.Sequence();

  const bool pbkdf2 = Is(derivation.ObjectId(), kPbkdf2);
  Der how = derivation.Sequence();
  const base::span<const uint8_t> salt = how.Octets();
  const uint64_t iterations = how.Integer();
  const uint64_t key_size = how.NextIsInteger() ? how.Integer() : kAesKeySize;
  // Left out, it would be SHA-1, which NSS does not use here.
  Der function = how.Sequence();
  const bool sha256 = Is(function.ObjectId(), kHmacSha256);

  const bool aes = Is(encryption.ObjectId(), kAes256Cbc);
  const base::span<const uint8_t> written_iv = encryption.Octets();
  if (!function.Ok() || !encryption.Ok() || !pbkdf2 || !sha256 || !aes ||
      iterations == 0 || iterations > kMaxIterations ||
      key_size != kAesKeySize) {
    return std::nullopt;
  }
  // NSS uses the IV with the two bytes DER puts before it (its tag, its
  // length): 14 are written.
  Bytes iv;
  if (written_iv.size() + 2 == kAesBlockSize) {
    iv = {CBS_ASN1_OCTETSTRING, static_cast<uint8_t>(written_iv.size())};
  }
  base::Extend(iv, written_iv);

  Bytes secret = HashedPassword(global_salt);
  const std::string_view password =
      base::as_string_view(base::span<const uint8_t>(secret));
  Bytes key(kAesKeySize);
  std::optional<Bytes> plain;
  if (PKCS5_PBKDF2_HMAC(password.data(), password.size(), salt.data(),
                        salt.size(), static_cast<uint32_t>(iterations),
                        EVP_sha256(), key.size(), key.data())) {
    plain = DecryptCbc(EVP_aes_256_cbc(), key, iv, data);
  }
  Wipe(secret);
  Wipe(key);
  return plain;
}

}  // namespace

std::optional<std::vector<uint8_t>> DecryptWithEmptyPrimaryPassword(
    base::span<const uint8_t> der,
    base::span<const uint8_t> global_salt) {
  // SEQUENCE { SEQUENCE { algorithm, parameters }, OCTET STRING data }
  Der content = Der(der).Sequence();
  Der algorithm = content.Sequence();
  const base::span<const uint8_t> data = content.Octets();
  const base::span<const uint8_t> id = algorithm.ObjectId();
  Der parameters = algorithm.Sequence();
  if (!content.Ok() || !parameters.Ok()) {
    return std::nullopt;
  }
  if (Is(id, kPbes2)) {
    return DecryptPbes2(parameters, data, global_salt);
  }
  if (Is(id, kPbeSha1TripleDes)) {
    return DecryptPbeSha1TripleDes(parameters, data, global_salt);
  }
  return std::nullopt;
}

NssKeys::NssKeys() = default;

NssKeys::~NssKeys() {
  for (auto& [id, key] : keys_) {
    Wipe(key);
  }
}

ReadStatus NssKeys::Open(const base::FilePath& profile) {
  DatabaseCopy copy;
  const ReadStatus status = copy.Open(profile.Append("key4.db"));
  if (status != ReadStatus::kOk) {
    return status;
  }
  // a11 is CKA_VALUE, a102 is CKA_ID.
  if (!copy.Has("metaData", {"id", "item1", "item2"}) ||
      !copy.Has("nssPrivate", {"a11", "a102"})) {
    return ReadStatus::kUnreadable;
  }
  std::vector<uint8_t> global_salt;
  {
    sql::Statement row(copy.db().GetUniqueStatement(
        "SELECT item1, item2 FROM metaData WHERE id = 'password'"));
    if (!row.Step()) {
      return ReadStatus::kUnreadable;
    }
    global_salt = row.ColumnBlobAsVector(0);
    const std::vector<uint8_t> check = row.ColumnBlobAsVector(1);
    // Another way of encrypting than the two Bro knows is not a password.
    Der content = Der(check).Sequence();
    Der algorithm = content.Sequence();
    const base::span<const uint8_t> id = algorithm.ObjectId();
    if (!algorithm.Ok() || (!Is(id, kPbes2) && !Is(id, kPbeSha1TripleDes))) {
      return ReadStatus::kUnreadable;
    }
    const std::optional<std::vector<uint8_t>> plain =
        DecryptWithEmptyPrimaryPassword(check, global_salt);
    if (!plain || base::as_string_view(base::span<const uint8_t>(*plain)) !=
                      kPasswordCheck) {
      return ReadStatus::kLocked;
    }
  }
  sql::Statement row(copy.db().GetUniqueStatement(
      "SELECT a102, a11 FROM nssPrivate WHERE a11 IS NOT NULL AND a102 IS NOT "
      "NULL LIMIT ?"));
  row.BindInt(0, kMaxKeys);
  while (row.Step()) {
    std::optional<std::vector<uint8_t>> key =
        DecryptWithEmptyPrimaryPassword(row.ColumnBlob(1), global_salt);
    if (key && (key->size() == kTripleDesKeySize ||
                key->size() == kAesKeySize)) {
      keys_.emplace_back(row.ColumnBlobAsVector(0), *std::move(key));
    }
  }
  return ReadStatus::kOk;
}

std::optional<std::string> NssKeys::Decrypt(
    base::span<const uint8_t> encrypted) const {
  // SEQUENCE { OCTET STRING key id, SEQUENCE { algorithm, OCTET STRING iv },
  //            OCTET STRING data }
  Der content = Der(encrypted).Sequence();
  const base::span<const uint8_t> key_id = content.Octets();
  Der algorithm = content.Sequence();
  const base::span<const uint8_t> data = content.Octets();
  const base::span<const uint8_t> id = algorithm.ObjectId();
  const base::span<const uint8_t> iv = algorithm.Octets();
  if (!content.Ok() || !algorithm.Ok()) {
    return std::nullopt;
  }
  // Since Firefox 144, AES; 3DES before.
  const EVP_CIPHER* cipher = Is(id, kAes256Cbc)      ? EVP_aes_256_cbc()
                             : Is(id, kTripleDesCbc) ? EVP_des_ede3_cbc()
                                                     : nullptr;
  if (!cipher) {
    return std::nullopt;
  }
  for (const auto& [its_id, key] : keys_) {
    if (!std::ranges::equal(its_id, key_id) ||
        key.size() != EVP_CIPHER_key_length(cipher)) {
      continue;
    }
    if (std::optional<std::vector<uint8_t>> plain =
            DecryptCbc(cipher, key, iv, data)) {
      std::string text(base::as_string_view(base::span<const uint8_t>(*plain)));
      Wipe(*plain);
      return text;
    }
  }
  return std::nullopt;
}

}  // namespace bro::importer
