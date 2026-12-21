#include "bro/browser/ai/page_watch.h"

#include <algorithm>
#include <map>
#include <utility>

#include "base/containers/fixed_flat_set.h"
#include "base/i18n/case_conversion.h"
#include "base/json/values_util.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ai/link_safety.h"
#include "bro/browser/ai/page_text.h"

namespace bro::ai {

namespace {

constexpr size_t kMaxTitle = 300;
// Under this, the page writes itself with its scripts, which Bro does not
// run: there is nothing to compare.
constexpr size_t kMinText = 80;
// A page to sign in says little more than its form.
constexpr size_t kMaxSignInText = 1'500;
// What the model gets of each side (its window is about 4,000 tokens).
constexpr size_t kMaxChange = 2'000;

std::u16string Cut(std::u16string text, size_t length) {
  if (text.size() > length) {
    text.resize(length);
  }
  return text;
}

std::u16string StringOf(const base::DictValue& dict, std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? Cut(base::UTF8ToUTF16(*value), kMaxTitle) : std::u16string();
}

base::Time TimeOf(const base::DictValue& dict, std::string_view key) {
  return base::ValueToTime(dict.Find(key)).value_or(base::Time());
}

std::vector<std::string> Words(std::string_view text) {
  return base::SplitString(
      base::UTF16ToUTF8(base::i18n::ToLower(base::UTF8ToUTF16(text))),
      " \t\n,;:.!?()[]\"'/", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
}

// A line that changes by itself: an hour, a date, how long ago, how many
// read it. Short: a sentence that has one is news all the same.
bool IsVolatile(std::string_view line) {
  static constexpr auto kTimeWords = base::MakeFixedFlatSet<std::string_view>({
      "a",       "ago",    "am",      "an",      "at",       "août",
      "avril",   "a.m",    "day",     "days",    "décembre", "fa",
      "février", "h",      "heure",   "heures",  "hier",     "hour",
      "hours",   "il",     "janvier", "jour",    "jours",    "juillet",
      "juin",    "just",   "le",      "lu",      "mai",      "mars",
      "min",     "minute", "minutes", "mis",     "mn",       "month",
      "months",  "mois",   "now",     "novembre", "octobre", "pm",
      "publié",  "s",      "sec",     "second",  "seconde",  "secondes",
      "seconds", "semaine", "semaines", "septembre", "today", "un",
      "une",     "updated", "views",  "vue",     "vues",     "week",
      "weeks",   "y",      "yesterday", "à",     "lectures",
      "january", "february", "march", "april",   "may",      "june",
      "july",    "august", "september", "october", "november", "december",
  });
  const std::vector<std::string> words = Words(line);
  if (words.empty()) {
    return true;  // "•", "—".
  }
  bool time = false;
  bool clock = line.find(':') != std::string_view::npos ||
               line.find('/') != std::string_view::npos;
  for (const std::string& word : words) {
    if (std::ranges::all_of(word, base::IsAsciiDigit<char>)) {
      continue;
    }
    if (!kTimeWords.contains(word)) {
      return false;
    }
    time = true;
  }
  // Numbers alone ("1299") may be a price.
  return time || clock;
}

std::vector<std::string_view> LinesOf(std::string_view text) {
  return base::SplitStringPiece(text, "\n", base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY);
}

// The lines of `lines` that `others` does not have (as many times).
std::string LinesNotIn(const std::vector<std::string_view>& lines,
                       const std::vector<std::string_view>& others) {
  std::map<std::string_view, int> counts;
  for (std::string_view line : others) {
    ++counts[line];
  }
  std::string out;
  for (std::string_view line : lines) {
    if (--counts[line] >= 0 || IsVolatile(line)) {
      continue;
    }
    if (!out.empty()) {
      out += '\n';
    }
    out += line;
    if (out.size() > kMaxChange) {
      std::string cut;
      base::TruncateUTF8ToByteSize(out, kMaxChange, &cut);
      return cut;
    }
  }
  return out;
}

bool HasAmount(std::string_view text) {
  static constexpr std::string_view kCurrencies[] = {"€", "$", "£", "eur",
                                                     "usd", "chf"};
  const std::string lower = base::ToLowerASCII(text);
  return std::ranges::any_of(kCurrencies,
                             [&](std::string_view currency) {
                               return lower.find(currency) !=
                                      std::string::npos;
                             }) &&
         std::ranges::any_of(lower, base::IsAsciiDigit<char>);
}

}  // namespace

PageWatch::PageWatch() = default;
PageWatch::PageWatch(const PageWatch&) = default;
PageWatch::PageWatch(PageWatch&&) = default;
PageWatch& PageWatch::operator=(const PageWatch&) = default;
PageWatch& PageWatch::operator=(PageWatch&&) = default;
PageWatch::~PageWatch() = default;

std::vector<PageWatch> ReadPageWatches(const base::ListValue& list) {
  std::vector<PageWatch> watches;
  for (const base::Value& item : list) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* url = dict ? dict->FindString("url") : nullptr;
    if (!id || !url || id->empty() || watches.size() >= kMaxPageWatches) {
      continue;
    }
    // Its text is a file of that name (page_watcher.cc).
    if (!std::ranges::all_of(*id, [](char c) {
          return base::IsAsciiAlphaNumeric(c) || c == '-';
        })) {
      continue;
    }
    PageWatch watch;
    watch.id = *id;
    watch.url = GURL(*url);
    if (!IsPublicWebAddress(watch.url)) {
      continue;
    }
    watch.title = StringOf(*dict, "title");
    watch.interest = StringOf(*dict, "interest");
    const int every = dict->FindInt("every").value_or(6);
    watch.every_hours =
        std::ranges::contains(kWatchEveryChoices, every) ? every : 6;
    watch.paused = dict->FindBool("paused").value_or(false);
    const int state = dict->FindInt("state").value_or(0);
    watch.state = state >= 0 && state <= static_cast<int>(
                                             PageWatch::State::kSignIn)
                      ? static_cast<PageWatch::State>(state)
                      : PageWatch::State::kOk;
    watch.last_look = TimeOf(*dict, "look");
    watch.last_change = TimeOf(*dict, "change");
    watch.last_news = StringOf(*dict, "news");
    watches.push_back(std::move(watch));
  }
  return watches;
}

base::ListValue WritePageWatches(const std::vector<PageWatch>& watches) {
  base::ListValue list;
  for (const PageWatch& watch : watches) {
    list.Append(base::DictValue()
                    .Set("id", watch.id)
                    .Set("url", watch.url.spec())
                    .Set("title", watch.title)
                    .Set("interest", watch.interest)
                    .Set("every", watch.every_hours)
                    .Set("paused", watch.paused)
                    .Set("state", static_cast<int>(watch.state))
                    .Set("look", base::TimeToValue(watch.last_look))
                    .Set("change", base::TimeToValue(watch.last_change))
                    .Set("news", watch.last_news));
  }
  return list;
}

bool IsActive(const PageWatch& watch) {
  return !watch.paused && (watch.state == PageWatch::State::kOk ||
                           watch.state == PageWatch::State::kUnreachable);
}

base::Time NextLook(const PageWatch& watch, base::Time now) {
  const int hours = watch.state == PageWatch::State::kUnreachable
                        ? kWatchEveryChoices.front()
                        : watch.every_hours;
  return std::min(watch.last_look, now) + base::Hours(hours);
}

const PageWatch* NextWatch(const std::vector<PageWatch>& watches,
                           base::Time now) {
  const PageWatch* next = nullptr;
  for (const PageWatch& watch : watches) {
    if (IsActive(watch) &&
        (!next || NextLook(watch, now) < NextLook(*next, now))) {
      next = &watch;
    }
  }
  return next;
}

Watchable WatchableFrom(const GURL& asked,
                        const GURL& final,
                        int status,
                        const PageText& page) {
  if (status == 401 || status == 403 ||
      (IsSignInAddress(final) && !IsSignInAddress(asked)) ||
      (page.asks_password && page.text.size() < kMaxSignInText)) {
    return Watchable::kSignIn;
  }
  return page.text.size() < kMinText ? Watchable::kNoText : Watchable::kYes;
}

TextChange CompareTexts(std::string_view before, std::string_view after) {
  const std::vector<std::string_view> old_lines = LinesOf(before);
  const std::vector<std::string_view> new_lines = LinesOf(after);
  return {LinesNotIn(old_lines, new_lines), LinesNotIn(new_lines, old_lines)};
}

bool MatchesInterest(const TextChange& change, std::u16string_view interest) {
  if (change.empty()) {
    return false;
  }
  static constexpr auto kSmall = base::MakeFixedFlatSet<std::string_view>({
      "des", "for", "les", "new", "nouveau", "nouvelle", "page", "que", "quand",
      "the", "une", "when",
  });
  const std::vector<std::string> asked = Words(base::UTF16ToUTF8(interest));
  const std::string text = base::UTF16ToUTF8(base::i18n::ToLower(
      base::UTF8ToUTF16(change.before + "\n" + change.after)));
  bool any_word = false;
  for (const std::string& word : asked) {
    if (word.size() < 3 || kSmall.contains(word)) {
      continue;
    }
    any_word = true;
    if ((word.starts_with("prix") || word.starts_with("tarif") ||
         word.starts_with("price")) &&
        HasAmount(text)) {
      return true;
    }
    // "disponibilité", "disponible": their start is enough.
    std::string start;
    base::TruncateUTF8ToByteSize(word, 8, &start);
    if (text.find(start) != std::string::npos) {
      return true;
    }
  }
  return !any_word;
}

}  // namespace bro::ai
