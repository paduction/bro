#ifndef BRO_BROWSER_ADBLOCK_LIST_STORE_H_
#define BRO_BROWSER_ADBLOCK_LIST_STORE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "bro/browser/adblock/list_manifest.h"

namespace bro::adblock {

// Raised when the compiler's output changes for the same text (a format, a
// new scriptlet): what is stored is then compiled again.
inline constexpr int kCompilerVersion = 1;

// Filters compiled and stored: the hashes of their files, empty if there is
// nothing (no network rule, for instance).
struct StoredRules {
  std::string network;
  std::string cosmetic;
};

// What the ad blocker keeps on disk (state.json).
struct StoredState {
  StoredState();
  StoredState(const StoredState&);
  StoredState(StoredState&&);
  StoredState& operator=(const StoredState&);
  StoredState& operator=(StoredState&&);
  ~StoredState();

  // The lists downloaded from the mirror.
  struct Lists {
    Lists();
    Lists(const Lists&);
    Lists(Lists&&);
    Lists& operator=(const Lists&);
    Lists& operator=(Lists&&);
    ~Lists();
    std::string version;
    // The lists shipped in the Bro that compiled them: another Bro compiles
    // them again (it may know more scriptlets).
    std::string bundled_version;
    std::vector<std::string> texts;  // Their hashes.
    StoredRules rules;
  };
  std::optional<Lists> lists;

  // The user's own rules ("Mes filtres"); their text is in the profile.
  struct User {
    User();
    User(const User&);
    User(User&&);
    User& operator=(const User&);
    User& operator=(User&&);
    ~User();
    std::string text;  // UserFiltersHash() of it.
    StoredRules rules;
    uint32_t understood = 0;
    std::vector<uint32_t> rejected_lines;
  };
  std::optional<User> user;

  // A version the subresource filter could not index: not tried again.
  std::string rejected_version;
};

std::string StateToJson(const StoredState& state);
// Sections that are not as written are left out.
StoredState StateFromJson(std::string_view json);

std::string UserFiltersHash(std::string_view text);

// The ad blocker's directory, in Bro's data directory. Files are named after
// their content's SHA-256, checked when read; state.json, replaced in one
// step, says which are in use. A crash at any moment leaves the old state or
// the new one, and a damaged file reads as an absent one.
//
// Blocks: for background sequences.
class ListStore {
 public:
  explicit ListStore(base::FilePath dir);
  ListStore(const ListStore&);
  ListStore& operator=(const ListStore&);
  ~ListStore();

  StoredState LoadState() const;
  bool SaveState(const StoredState& state) const;

  // A downloaded list, checked against the manifest both ways.
  std::optional<std::string> ReadList(const ListManifest::List& list) const;
  bool WriteList(const ListManifest::List& list, std::string_view text) const;

  // Compiled rules: returns their hash, empty for no bytes; nothing if they
  // could not be written.
  std::optional<std::string> WriteRules(std::string_view bytes) const;
  std::optional<std::string> ReadRules(const std::string& sha256) const;
  base::FilePath RulesPath(const std::string& sha256) const;

  // The ruleset file `base`, then the stored rules `sha256`, in one file
  // named `name` (made once). Empty path on error.
  base::FilePath Combine(const base::FilePath& base,
                         const std::string& sha256,
                         const std::string& name) const;

  // Deletes what neither `state` nor the combined file `name` uses.
  void DeleteUnused(const StoredState& state, const std::string& name) const;

 private:
  base::FilePath File(const char* folder, const std::string& name) const;
  std::optional<std::string> Read(const base::FilePath& path,
                                  const std::string& sha256,
                                  size_t max_size) const;

  base::FilePath dir_;
};

}  // namespace bro::adblock

#endif  // BRO_BROWSER_ADBLOCK_LIST_STORE_H_
