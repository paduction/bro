#include "bro/adblock/compiler/cosmetic_compiler.h"

#include <algorithm>
#include <iterator>
#include <array>

#include "base/check_op.h"
#include "base/containers/extend.h"
#include "base/containers/span.h"
#include "base/numerics/byte_conversions.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "bro/adblock/compiler/list_text.h"
#include "bro/adblock/cosmetic_rules.h"

namespace bro::adblock {

namespace {

// The scriptlets scriptlets.js implements: uBlock Origin's names and
// aliases. Nothing else can be called.
constexpr auto kScriptlets =
    std::to_array<std::pair<std::string_view, std::string_view>>({
        {"set", "set-constant"},
        {"set-constant", "set-constant"},
        {"json-prune", "json-prune"},
        {"aopr", "abort-on-property-read"},
        {"abort-on-property-read", "abort-on-property-read"},
        {"aopw", "abort-on-property-write"},
        {"abort-on-property-write", "abort-on-property-write"},
        {"bro-youtube", "bro-youtube"},
    });

// Pseudo-classes Blink does not know: such rules would be dropped anyway.
// Prefixes, after the ":".
constexpr auto kUnsupported = std::to_array<std::string_view>(
    {"-abp-", "has-text", "contains", "xpath", "upward", "remove", "style",
     "matches-css", "min-text-length", "watch-attr", "matches-path",
     "matches-attr", "matches-prop", "others", "if", "if-not", "nth-ancestor",
     "properties"});

bool IsUnsupported(std::string_view selector) {
  for (size_t colon = selector.find(':'); colon != std::string_view::npos;
       colon = selector.find(':', colon + 1)) {
    const std::string_view name = selector.substr(colon + 1);
    if (std::ranges::any_of(kUnsupported, [&](std::string_view prefix) {
          return name.starts_with(prefix);
        })) {
      return true;
    }
  }
  return false;
}

struct DomainList {
  std::vector<std::string> include;
  std::vector<std::string> exclude;
};

// "a.com,~b.a.com".
DomainList SplitDomains(std::string_view text) {
  DomainList domains;
  for (std::string_view part : base::SplitStringPiece(
           text, ",", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
    std::string domain = Lower(Strip(part));
    if (domain.empty()) {
      continue;
    }
    if (domain.starts_with('~')) {
      domains.exclude.push_back(domain.substr(1));
    } else {
      domains.include.push_back(std::move(domain));
    }
  }
  return domains;
}

// `selector` without its [attribute] parts, nor the (arguments) of its
// pseudo-classes: the classes and ids there are not required (:not(.x)).
std::string WithoutArguments(std::string_view selector) {
  std::string text;
  while (!selector.empty()) {
    const size_t open = selector.find('[');
    const size_t close = open == std::string_view::npos
                             ? std::string_view::npos
                             : selector.find(']', open);
    if (close == std::string_view::npos) {
      text += selector;
      break;
    }
    text += selector.substr(0, open);
    selector.remove_prefix(close + 1);
  }
  // Parentheses that match, nested ones included; the others stay.
  std::string result;
  std::vector<size_t> open;
  for (char c : text) {
    if (c == ')' && !open.empty()) {
      result.resize(open.back());
      open.pop_back();
      continue;
    }
    if (c == '(') {
      open.push_back(result.size());
    }
    result += c;
  }
  return result;
}

// The size of the escaped character ("\:") at `index`, 0 if there is none.
size_t EscapeSize(std::string_view text, size_t index) {
  if (text[index] != '\\' || index + 1 >= text.size() ||
      text[index + 1] == '\n') {
    return 0;
  }
  return 1 + CharSize(text, index + 1);
}

// The end of the CSS name that starts at `index`, or `index` if none does.
size_t NameEnd(std::string_view text, size_t index) {
  auto is_start = [&](size_t i) {
    return i < text.size() && (base::IsAsciiAlpha(text[i]) || text[i] == '_');
  };
  if (index >= text.size()) {
    return index;
  }
  size_t end = index;
  if (is_start(index)) {
    end = index + 1;
  } else if (text[index] == '-' &&
             (is_start(index + 1) ||
              (index + 1 < text.size() && text[index + 1] == '-'))) {
    end = index + 2;
  } else if (const size_t escape = EscapeSize(text, index)) {
    end = index + escape;
  } else {
    return index;
  }
  while (end < text.size()) {
    if (text[end] == '-') {
      ++end;
    } else if (IsWordChar(text, end)) {
      end += CharSize(text, end);
    } else if (const size_t escape = EscapeSize(text, end)) {
      end += escape;
    } else {
      break;
    }
  }
  return end;
}

// A class or id (".x", "#y") that must be in the page for `selector` to
// match, if any.
std::optional<std::string> SelectorKey(std::string_view selector) {
  const std::string text = WithoutArguments(selector);
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '.' && text[i] != '#') {
      continue;
    }
    const size_t end = NameEnd(text, i + 1);
    if (end == i + 1) {
      continue;
    }
    std::string key(1, text[i]);
    std::ranges::copy_if(std::string_view(text).substr(i + 1, end - i - 1),
                         std::back_inserter(key),
                         [](char c) { return c != '\\'; });
    return key;
  }
  return std::nullopt;
}

// "name, a, b\, c" as "name\ta\tb, c", with the scriptlet's full name;
// nothing for one Bro does not have.
std::optional<std::string> ParseScriptlet(std::string_view body) {
  std::vector<std::string> args;
  std::string current;
  bool escaped = false;
  for (char c : body) {
    if (escaped) {
      current += c;
      escaped = false;
    } else if (c == '\\') {
      escaped = true;
    } else if (c == ',') {
      args.emplace_back(Strip(current));
      current.clear();
    } else {
      current += c;
    }
  }
  args.emplace_back(Strip(current));
  for (std::string& arg : args) {
    if (arg.size() > 1 && arg.front() == arg.back() &&
        (arg.front() == '\'' || arg.front() == '"')) {
      arg = arg.substr(1, arg.size() - 2);
    }
    if (arg.find_first_of("\t\n") != std::string::npos) {
      return std::nullopt;
    }
  }
  std::string_view name = args.front();
  if (name.ends_with(".js")) {
    name.remove_suffix(3);
  }
  const auto scriptlet = std::ranges::find(
      kScriptlets, name, &std::pair<std::string_view, std::string_view>::first);
  if (scriptlet == kScriptlets.end()) {
    return std::nullopt;
  }
  args.front() = std::string(scriptlet->second);
  return base::JoinString(args, "\t");
}

// The site of an exception's pattern ("||site^"), or nothing.
std::string_view PatternSite(std::string_view pattern) {
  if (!pattern.starts_with("||")) {
    return {};
  }
  pattern.remove_prefix(2);
  if (pattern.ends_with('^')) {
    pattern.remove_suffix(1);
  }
  const bool is_site = std::ranges::all_of(pattern, [](char c) {
    return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '.' ||
           c == '-';
  });
  return is_site ? pattern : std::string_view();
}

// The strings of the output, each written once.
class Blob {
 public:
  struct Ref {
    uint32_t offset = 0;
    uint32_t size = 0;
  };

  Ref Add(std::string text) {
    const Ref ref = {base::checked_cast<uint32_t>(text_.size()),
                     base::checked_cast<uint32_t>(text.size())};
    const auto [it, added] = refs_.try_emplace(std::move(text), ref);
    if (added) {
      text_ += it->first;
    }
    return it->second;
  }

  // `items` joined by "\n", without duplicates.
  Ref AddList(const std::vector<std::string>& items) {
    absl::flat_hash_set<std::string_view> seen;
    std::string list;
    for (const std::string& item : items) {
      if (!seen.insert(item).second) {
        continue;
      }
      if (seen.size() > 1) {
        list += '\n';
      }
      list += item;
    }
    return Add(std::move(list));
  }

  const std::string& text() const { return text_; }

 private:
  std::string text_;
  absl::flat_hash_map<std::string, Ref> refs_;
};

}  // namespace

CosmeticCompiler::CosmeticCompiler() = default;
CosmeticCompiler::~CosmeticCompiler() = default;

CosmeticCompiler::Domain::Domain() = default;
CosmeticCompiler::Domain::Domain(Domain&&) = default;
CosmeticCompiler::Domain& CosmeticCompiler::Domain::operator=(Domain&&) =
    default;
CosmeticCompiler::Domain::~Domain() = default;

CosmeticCompiler::Domain& CosmeticCompiler::DomainFor(std::string_view name) {
  const auto [it, added] =
      domain_index_.try_emplace(std::string(name), domains_.size());
  if (added) {
    domains_.emplace_back(std::string(name), Domain());
  }
  return domains_[it->second].second;
}

void CosmeticCompiler::AddList(std::string_view text) {
  ForEachLine(text, [this](std::string_view line) { AddLine(line); });
}

CosmeticCompiler::Line CosmeticCompiler::AddLine(std::string_view line) {
  line = Strip(line);
  if (line.empty() || line[0] == '!' || line[0] == '[') {
    return Line::kNothing;
  }

  // Network exceptions that turn cosmetic filtering off.
  const size_t dollar = line.rfind('$');
  if (line.starts_with("@@") && dollar != std::string_view::npos) {
    uint32_t flags = 0;
    for (std::string_view option : base::SplitStringPiece(
             line.substr(dollar + 1), ",", base::KEEP_WHITESPACE,
             base::SPLIT_WANT_ALL)) {
      if (option == "elemhide" || option == "ehide") {
        flags |= CosmeticRules::kNoCosmetic;
      } else if (option == "generichide" || option == "ghide") {
        flags |= CosmeticRules::kNoGeneric;
      }
    }
    const std::string_view site = PatternSite(line.substr(2, dollar - 2));
    if (!flags || site.empty()) {
      return Line::kSkipped;
    }
    DomainFor(site).flags |= flags;
    return Line::kKept;
  }

  std::string_view separator = "#@#";
  size_t position = line.find(separator);
  if (position == std::string_view::npos) {
    separator = "##";
    position = line.find(separator);
  }
  if (position == std::string_view::npos) {
    return Line::kSkipped;
  }
  const bool unhide = separator == "#@#";
  const std::string_view body = line.substr(position + separator.size());
  if (line.contains("#?#") || line.contains("#$#") || body.starts_with('^')) {
    return Line::kSkipped;
  }
  const DomainList domains = SplitDomains(line.substr(0, position));

  if (body.starts_with("+js(") && body.ends_with(')')) {
    std::optional<std::string> scriptlet;
    if (!unhide) {
      scriptlet = ParseScriptlet(body.substr(4, body.size() - 5));
    }
    if (!scriptlet || domains.include.empty()) {
      return Line::kSkipped;
    }
    for (const std::string& domain : domains.include) {
      DomainFor(domain).scriptlets.push_back(*scriptlet);
    }
    return Line::kKept;
  }

  const std::string selector(Strip(body));
  if (selector.empty() || IsUnsupported(selector)) {
    return Line::kSkipped;
  }
  if (unhide) {
    for (const std::string& domain : domains.include) {
      DomainFor(domain).unhide.push_back(selector);
    }
    if (domains.include.empty() &&
        generic_unhide_seen_.insert(selector).second) {
      generic_unhide_.push_back(selector);
    }
    return Line::kKept;
  }
  for (const std::string& domain : domains.include) {
    DomainFor(domain).hide.push_back(selector);
  }
  if (domains.include.empty() && generic_seen_.insert(selector).second) {
    generic_.emplace_back(selector, SelectorKey(selector));
  }
  for (const std::string& domain : domains.exclude) {
    DomainFor(domain).unhide.push_back(selector);
  }
  return Line::kKept;
}

std::vector<uint8_t> CosmeticCompiler::Build(Exceptions exceptions) {
  if (exceptions == Exceptions::kKept) {
    for (const std::string& selector : generic_unhide_) {
      DomainFor("*").unhide.push_back(selector);
    }
  }

  std::vector<std::string> always;
  std::vector<std::pair<std::string, std::vector<std::string>>> by_key;
  absl::flat_hash_map<std::string, size_t> key_index;
  for (const auto& [selector, key] : generic_) {
    if (generic_unhide_seen_.contains(selector)) {
      continue;
    }
    if (!key) {
      always.push_back(selector);
      continue;
    }
    const auto [it, added] = key_index.try_emplace(*key, by_key.size());
    if (added) {
      by_key.emplace_back(*key, std::vector<std::string>());
    }
    by_key[it->second].second.push_back(selector);
  }

  // The blob's strings in the order of the script, then the tables sorted
  // (by bytes) for the agent's binary searches.
  struct Entry {
    std::string name;
    std::vector<Blob::Ref> strings;
    uint32_t flags = 0;
  };
  Blob blob;
  const Blob::Ref always_ref = blob.AddList(always);
  std::vector<Entry> generic;
  for (const auto& [key, selectors] : by_key) {
    const Blob::Ref name = blob.Add(key);
    const Blob::Ref list = blob.AddList(selectors);
    generic.push_back({key, {name, list}});
  }
  std::ranges::sort(generic, {}, &Entry::name);
  std::vector<Entry> domains;
  for (const auto& [name, domain] : domains_) {
    const Blob::Ref name_ref = blob.Add(name);
    const Blob::Ref hide = blob.AddList(domain.hide);
    const Blob::Ref unhide = blob.AddList(domain.unhide);
    const Blob::Ref scriptlets = blob.AddList(domain.scriptlets);
    domains.push_back(
        {name, {name_ref, hide, unhide, scriptlets}, domain.flags});
  }
  std::ranges::sort(domains, {}, &Entry::name);

  const size_t generic_offset = CosmeticRules::kHeaderSize;
  const size_t domain_offset =
      generic_offset + generic.size() * CosmeticRules::kGenericEntrySize;
  const size_t blob_offset =
      domain_offset + domains.size() * CosmeticRules::kDomainEntrySize;

  std::vector<uint8_t> out;
  out.reserve(blob_offset + blob.text().size());
  auto write = [&out](size_t value) {
    base::Extend(out, base::U32ToLittleEndian(
                          base::checked_cast<uint32_t>(value)));
  };
  auto write_ref = [&](const Blob::Ref& ref) {
    write(blob_offset + ref.offset);
    write(ref.size);
  };
  base::Extend(out, base::as_byte_span(CosmeticRules::kMagic));
  write(CosmeticRules::kVersion);
  write_ref(always_ref);
  write(generic.size());
  write(generic_offset);
  write(domains.size());
  write(domain_offset);
  for (const Entry& entry : generic) {
    std::ranges::for_each(entry.strings, write_ref);
  }
  for (const Entry& entry : domains) {
    std::ranges::for_each(entry.strings, write_ref);
    write(entry.flags);
  }
  CHECK_EQ(out.size(), blob_offset);
  base::Extend(out, base::as_byte_span(blob.text()));
  return out;
}

}  // namespace bro::adblock
