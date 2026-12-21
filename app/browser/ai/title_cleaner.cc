#include "bro/browser/ai/title_cleaner.h"

#include <algorithm>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/i18n/case_conversion.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

namespace bro::ai {

namespace {

constexpr size_t kMaxShort = 60;

// Lower case letters and digits, without the usual accents: "Wikipédia" is
// the "wikipedia" of its address.
std::u16string Plain(std::u16string_view text) {
  std::u16string out;
  for (const char16_t c : base::i18n::ToLower(text)) {
    if (base::IsAsciiAlphaNumeric(c)) {
      out += c;
    } else if (c == u'é' || c == u'è' || c == u'ê' || c == u'ë') {
      out += u'e';
    } else if (c == u'à' || c == u'â' || c == u'ä') {
      out += u'a';
    } else if (c == u'ô' || c == u'ö') {
      out += u'o';
    } else if (c == u'î' || c == u'ï') {
      out += u'i';
    } else if (c == u'û' || c == u'ù' || c == u'ü') {
      out += u'u';
    } else if (c == u'ç') {
      out += u'c';
    } else if (c >= 0x370) {
      // Other alphabets, not the punctuation (general: 0x2000 to 0x206F).
      if (c < 0x2000 || c > 0x206F) {
        out += c;
      }
    }
  }
  return out;
}

// The names in the address: its labels but "www" and the ending.
std::vector<std::u16string> SiteNames(const GURL& url) {
  std::string host(url.host());
  const size_t registry =
      net::registry_controlled_domains::GetCanonicalHostRegistry(
          host, net::registry_controlled_domains::EXCLUDE_UNKNOWN_REGISTRIES,
          net::registry_controlled_domains::EXCLUDE_PRIVATE_REGISTRIES)
          .value_or(std::string_view())
          .size();
  if (registry > 0 && host.size() > registry + 1) {
    host.resize(host.size() - registry - 1);
  }
  std::vector<std::u16string> names;
  for (const std::string& label : base::SplitString(
           host, ".", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (label != "www" && label.size() >= 3) {
      names.push_back(Plain(base::UTF8ToUTF16(label)));
    }
  }
  return names;
}

bool IsSiteName(std::u16string_view part,
                const std::vector<std::u16string>& names) {
  const std::u16string plain = Plain(part);
  // "Amazon.fr", "Le Monde" (lemonde.fr), "YouTube": the name, with a few
  // letters more at most.
  return plain.size() >= 2 &&
         std::ranges::any_of(names, [&](const std::u16string& name) {
           return plain == name ||
                  (plain.find(name) != std::u16string::npos &&
                   plain.size() <= name.size() + 3);
         });
}

constexpr std::u16string_view kSeparators[] = {u" | ", u" - ", u" – ",
                                               u" — ", u" · ", u" • "};
// After a name at the start only: elsewhere, they are the title's.
constexpr std::u16string_view kStartSeparators[] = {
    u" | ", u" - ", u" – ", u" — ", u" · ", u" • ", u" : ", u"\u00A0: ", u": "};

std::u16string_view Trimmed(std::u16string_view text) {
  return base::TrimWhitespace(text, base::TRIM_ALL);
}

}  // namespace

std::pair<std::u16string_view, std::u16string_view> SplitTitleCount(
    std::u16string_view title) {
  size_t i = 0;
  if (title.starts_with(u'(')) {
    ++i;
    while (i < title.size() && i < 8 &&
           (base::IsAsciiDigit(title[i]) || title[i] == u'+')) {
      ++i;
    }
    if (i > 1 && i + 1 < title.size() && title[i] == u')' &&
        title[i + 1] == u' ') {
      return {title.substr(0, i + 2), title.substr(i + 2)};
    }
  }
  return {std::u16string_view(), title};
}

std::u16string RemoveSiteName(std::u16string_view title, const GURL& url) {
  const std::vector<std::u16string> names = SiteNames(url);
  std::u16string_view rest = Trimmed(title);
  if (names.empty()) {
    return std::u16string(rest);
  }
  for (bool found = true; found;) {
    found = false;
    size_t end = std::u16string_view::npos;
    size_t end_length = 0;
    for (std::u16string_view separator : kSeparators) {
      const size_t at = rest.rfind(separator);
      if (at != std::u16string_view::npos &&
          (end == std::u16string_view::npos || at > end)) {
        end = at;
        end_length = separator.size();
      }
    }
    if (end != std::u16string_view::npos && end > 0 &&
        IsSiteName(rest.substr(end + end_length), names)) {
      rest = Trimmed(rest.substr(0, end));
      found = true;
      continue;
    }
    size_t start = std::u16string_view::npos;
    size_t start_length = 0;
    for (std::u16string_view separator : kStartSeparators) {
      const size_t at = rest.find(separator);
      if (at < start) {
        start = at;
        start_length = separator.size();
      }
    }
    if (start != std::u16string_view::npos && start > 0 &&
        IsSiteName(rest.substr(0, start), names) &&
        !Trimmed(rest.substr(start + start_length)).empty()) {
      rest = Trimmed(rest.substr(start + start_length));
      found = true;
    }
  }
  return std::u16string(rest.empty() ? title : rest);
}

std::u16string_view FirstPart(std::u16string_view title) {
  size_t end = std::u16string_view::npos;
  for (std::u16string_view separator : kStartSeparators) {
    end = std::min(end, title.find(separator));
  }
  if (end == std::u16string_view::npos) {
    return std::u16string_view();
  }
  const std::u16string_view first = Trimmed(title.substr(0, end));
  return base::SplitStringPiece(first, base::kWhitespaceUTF16,
                                base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)
                     .size() >= 3
             ? first
             : std::u16string_view();
}

bool CanShortenTitle(std::u16string_view title) {
  return title.size() <= 400 && title.find(u"://") == std::u16string_view::npos &&
         base::SplitStringPiece(title, base::kWhitespaceUTF16,
                                base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)
                 .size() >= 4;
}

std::u16string CheckedShortTitle(std::u16string_view answer,
                                 std::u16string_view title) {
  answer = base::TrimString(Trimmed(answer), u"\"“”«»'. \u00A0",
                            base::TRIM_ALL);
  if (answer.size() < 3 || answer.size() > kMaxShort ||
      answer.size() >= title.size() ||
      answer.find_first_of(u"\n\r") != std::u16string_view::npos) {
    return std::u16string();
  }
  base::flat_set<std::u16string> words;
  for (std::u16string_view word : base::SplitStringPiece(
           title, base::kWhitespaceUTF16, base::TRIM_WHITESPACE,
           base::SPLIT_WANT_NONEMPTY)) {
    words.insert(Plain(word));
  }
  size_t found = 0;
  for (std::u16string_view word : base::SplitStringPiece(
           answer, base::kWhitespaceUTF16, base::TRIM_WHITESPACE,
           base::SPLIT_WANT_NONEMPTY)) {
    const std::u16string plain = Plain(word);
    if (plain.empty()) {
      continue;  // A dash.
    }
    if (!words.contains(plain)) {
      return std::u16string();
    }
    ++found;
  }
  if (found == 0) {
    return std::u16string();
  }
  // "chats domestiques", its article gone, starts as the title did.
  std::u16string shorter(answer);
  const std::u16string_view first = Trimmed(title).substr(0, 1);
  if (base::i18n::ToLower(first) != first) {
    shorter = base::i18n::ToUpper(shorter.substr(0, 1)) + shorter.substr(1);
  }
  return shorter;
}

}  // namespace bro::ai
