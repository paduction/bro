#include "bro/adblock/compiler/filter_compiler.h"

#include <utility>

#include "base/strings/string_util.h"
#include "bro/adblock/compiler/cosmetic_compiler.h"
#include "bro/adblock/compiler/list_text.h"
#include "components/subresource_filter/core/common/indexed_ruleset.h"
#include "components/subresource_filter/core/common/unindexed_ruleset.h"
#include "components/subresource_filter/tools/rule_parser/rule_parser.h"
#include "components/subresource_filter/tools/ruleset_converter/rule_stream.h"
#include "components/url_pattern_index/proto/rules.pb.h"
#include "third_party/protobuf/src/google/protobuf/io/zero_copy_stream_impl_lite.h"

namespace bro::adblock {

namespace {

// proto::UrlRule::bro_list, as Chromium's converter sets it.
constexpr uint32_t kAds = 1;
constexpr uint32_t kTrackers = 2;

// The converter's own default: only what the subresource filter applies.
constexpr int kChromeVersion = 59;

// Chromium's ruleset_converter, rule by rule: its streams log every rule
// they skip, and would not tell which.
class NetworkCompiler {
 public:
  NetworkCompiler() : output_(&ruleset_), writer_(&output_) {}

  // The rule of `line`, if it is a network rule the filter can apply.
  bool Parse(std::string_view line, url_pattern_index::proto::UrlRule& rule) {
    if (parser_.Parse(line) != url_pattern_index::proto::RULE_TYPE_URL) {
      return false;
    }
    rule = parser_.url_rule().ToProtobuf();
    return !subresource_filter::DeleteUrlRuleOrAmend(&rule, kChromeVersion);
  }

  void Add(url_pattern_index::proto::UrlRule& rule, uint32_t list) {
    rule.set_bro_list(list);
    ok_ = ok_ && writer_.AddUrlRule(rule);
    ++count_;
  }

  uint32_t count() const { return count_; }

  // The ruleset; empty on error too.
  std::string Finish() {
    if (!ok_ || !writer_.Finish()) {
      return std::string();
    }
    return std::move(ruleset_);
  }

 private:
  subresource_filter::RuleParser parser_;
  std::string ruleset_;
  google::protobuf::io::StringOutputStream output_;
  subresource_filter::UnindexedRulesetWriter writer_;
  bool ok_ = true;
  uint32_t count_ = 0;
};

// A rule without options that would block every request of every site: a line
// being typed ("||", "*") more than a wish.
bool BlocksEverything(const url_pattern_index::proto::UrlRule& rule) {
  return rule.semantics() ==
             url_pattern_index::proto::RULE_SEMANTICS_BLOCKLIST &&
         rule.initiator_domains().empty() &&
         base::ContainsOnlyChars(rule.url_pattern(), "*");
}

}  // namespace

CompiledFilters::CompiledFilters() = default;
CompiledFilters::CompiledFilters(CompiledFilters&&) = default;
CompiledFilters& CompiledFilters::operator=(CompiledFilters&&) = default;
CompiledFilters::~CompiledFilters() = default;

CompiledFilters CompileLists(base::span<const FilterListText> lists) {
  CompiledFilters result;
  NetworkCompiler network;
  CosmeticCompiler cosmetic;
  for (const FilterListText& list : lists) {
    const std::string text = ValidUtf8(list.text);
    ForEachLine(text, [&](std::string_view line) {
      if (cosmetic.AddLine(line) == CosmeticCompiler::Line::kKept) {
        ++result.understood;
      }
      url_pattern_index::proto::UrlRule rule;
      if (network.Parse(line, rule)) {
        network.Add(rule, list.trackers ? kTrackers : kAds);
      }
    });
  }
  result.understood += network.count();
  result.network = network.Finish();
  result.cosmetic = cosmetic.Build();
  return result;
}

CompiledFilters CompileUserFilters(std::string_view source) {
  CompiledFilters result;
  NetworkCompiler network;
  CosmeticCompiler cosmetic;
  // Says which rules the filter's index takes (a domain in Unicode, for
  // instance, is not one). The browser makes the real index.
  subresource_filter::RulesetIndexer indexer(/*ruleset_id=*/1);
  const std::string text = ValidUtf8(source);
  uint32_t number = 0;
  ForEachLine(text, [&](std::string_view line) {
    ++number;
    const CosmeticCompiler::Line kind = cosmetic.AddLine(line);
    if (kind == CosmeticCompiler::Line::kNothing) {
      return;
    }
    bool understood = kind == CosmeticCompiler::Line::kKept;
    // "#?#" and "#$#" rules (other blockers') parse as addresses, and an
    // address has no space: a sentence is not a rule.
    url_pattern_index::proto::UrlRule rule;
    if (!line.contains("#?#") && !line.contains("#$#") &&
        network.Parse(Strip(line), rule) &&
        !rule.url_pattern().contains(' ') &&
        (line.contains('$') || !BlocksEverything(rule)) &&
        indexer.AddUrlRule(rule)) {
      network.Add(rule, kAds);
      understood = true;
    }
    if (understood) {
      ++result.understood;
    } else {
      result.rejected_lines.push_back(number);
    }
  });
  result.network = network.Finish();
  result.cosmetic = cosmetic.Build(CosmeticCompiler::Exceptions::kKept);
  return result;
}

}  // namespace bro::adblock
