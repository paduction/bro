#ifndef BRO_BROWSER_IMPORT_NSS_TEST_DATA_H_
#define BRO_BROWSER_IMPORT_NSS_TEST_DATA_H_

// Made-up keys and passwords, encrypted as a Firefox profile keeps them: not
// by Bro's code but by the Nss class of scripts/fake-browsers.py (hashlib and
// openssl), in hexadecimal, the texts in base64.
namespace bro::importer::nss_test {

constexpr char kSalt[] = "38b4e652e44da7f2370d9e260e27136550a4a3a6";
// "password-check", with AES (PBES2), with 3DES, and behind a primary
// password ("principal").
constexpr char kCheck[] =
    "308182306e06092a864886f70d01050d3061304206092a864886f70d01050c30350420"
    "ce6e118d264aad6cb6dd210faf94acd3cf92c190237cb11f5d108cf259302639020227"
    "10020120300a06082a864886f70d0209301b060960864801650304012a040e38b370a1"
    "b5769fa0f1483f959df20410f4d41a226b53f71a7f53c44570b54c6b";
constexpr char kOldCheck[] =
    "303c3028060b2a864886f70d010c05010330190414ce6e118d264aad6cb6dd210faf94"
    "acd3cf92c19002010104105f828e0feb580e0a103592a6af231644";
constexpr char kLockedCheck[] =
    "308182306e06092a864886f70d01050d3061304206092a864886f70d01050c30350420"
    "ce6e118d264aad6cb6dd210faf94acd3cf92c190237cb11f5d108cf259302639020227"
    "10020120300a06082a864886f70d0209301b060960864801650304012a040e38b370a1"
    "b5769fa0f1483f959df20410d6841e90056f17265fd0dd92cb235d4f";
// The two keys, their ids, and how the profile keeps them.
constexpr char kTripleDesId[] = "f8000000000000000000000000000001";
constexpr char kTripleDesKey[] =
    "d07f5c0c332f8b1224083fd22b902f8911e81818f8c99d5d";
constexpr char kAesId[] = "5d9831957504d90e945de2e8f54ee781";
constexpr char kWrappedTripleDes[] =
    "308192306e06092a864886f70d01050d3061304206092a864886f70d01050c30350420"
    "f130d60fcf04bd93f50ae69514da8c659ce2b10cccdaebf990d19838b0d7ec0b020227"
    "10020120300a06082a864886f70d0209301b060960864801650304012a040e3e97818e"
    "cb96c4dbadbe1722234a0420f50162dbf595d6c0550ee8724930b6d94a79202329e568"
    "e14df7b65b1d76825a";
constexpr char kWrappedAes[] =
    "3081a2306e06092a864886f70d01050d3061304206092a864886f70d01050c30350420"
    "ec636a8ac0a1271e5866279238aaf84e58056d8f2fa8edd094ba97ae8b15442e020227"
    "10020120300a06082a864886f70d0209301b060960864801650304012a040ee2db611a"
    "91bfe39469733a928fa30430cb237bd5093697e40732084484a7207779553adb8fd10b"
    "a79e17f7502b358b787ea5269f0a012bac9845f25e47ecf9e5";
constexpr char kOldWrappedTripleDes[] =
    "304c3028060b2a864886f70d010c05010330190414237cb11f5d108cf25930263938b3"
    "70a1b5769fa00201010420be6baa4f4d20d1e0ff47d5f6cb9590cfd77e861f5437ddb1"
    "e75598cd98d83100";
// "motdepasse-é", as in logins.json, with each.
constexpr char kTripleDesText[] =
    "MDoEEPgAAAAAAAAAAAAAAAAAAAEwFAYIKoZIhvcNAwcECEKyTGuk5u0kBBDI08F87OFk10"
    "c5zO8r2VIz";
constexpr char kAesText[] =
    "MEMEEF2YMZV1BNkOlF3i6PVO54EwHQYJYIZIAWUDBAEqBBDFUBgwA3JVX9I18Rgp+ziMBB"
    "AsEPUrzPXs07t4A4RmNAy7";

}  // namespace bro::importer::nss_test

#endif  // BRO_BROWSER_IMPORT_NSS_TEST_DATA_H_
