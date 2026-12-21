#ifndef BRO_ADBLOCK_COMPILER_COSMETIC_COMPILER_H_
#define BRO_ADBLOCK_COMPILER_COSMETIC_COMPILER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_set.h"

namespace bro::adblock {

// Compiles the cosmetic part of the filter lists (element hiding, its
// exceptions, scriptlets) into what Bro's page agent reads (CosmeticRules).
//
// This is scripts/adblock_cosmetic.py, which makes the rules shipped in the
// app, in C++ for the lists Bro downloads: the same lists give the same
// bytes, order included (cosmetic_compiler_unittest.cc). Change both
// together, and raise kCompilerVersion (list_store.h).
//
// The lists come from the network: they can only name the scriptlets written
// in the app (app/adblock/scriptlets.js), never bring code.
class CosmeticCompiler {
 public:
  enum class Line {
    kNothing,  // Empty, or a comment.
    kKept,
    kSkipped,  // Not a cosmetic rule, or one Bro cannot apply.
  };

  CosmeticCompiler();
  CosmeticCompiler(const CosmeticCompiler&) = delete;
  CosmeticCompiler& operator=(const CosmeticCompiler&) = delete;
  ~CosmeticCompiler();

  // `text` and `line` are valid UTF-8 (ValidUtf8).
  void AddList(std::string_view text);
  Line AddLine(std::string_view line);

  // The user's own rules are read beside the lists', not merged with them:
  // their exceptions for every site (`#@#.ad`) must then reach the page, as
  // exceptions of the domain "*". The lists' are applied here.
  enum class Exceptions { kApplied, kKept };
  std::vector<uint8_t> Build(Exceptions exceptions = Exceptions::kApplied);

 private:
  struct Domain {
    Domain();
    Domain(Domain&&);
    Domain& operator=(Domain&&);
    ~Domain();
    std::vector<std::string> hide;
    std::vector<std::string> unhide;
    std::vector<std::string> scriptlets;
    uint32_t flags = 0;
  };
  Domain& DomainFor(std::string_view name);

  // In the order the lists first name them: the output depends on it.
  std::vector<std::pair<std::string, Domain>> domains_;
  absl::flat_hash_map<std::string, size_t> domain_index_;
  // Generic selectors, with the class or id each needs in the page, if any.
  std::vector<std::pair<std::string, std::optional<std::string>>> generic_;
  absl::flat_hash_set<std::string> generic_seen_;
  std::vector<std::string> generic_unhide_;
  absl::flat_hash_set<std::string> generic_unhide_seen_;
};

}  // namespace bro::adblock

#endif  // BRO_ADBLOCK_COMPILER_COSMETIC_COMPILER_H_
