#include "bro/browser/spaces/notification_count.h"

#include <algorithm>
#include <array>

#include "base/strings/string_util.h"

namespace bro::spaces {

namespace {

constexpr int kMax = 99999;

// "(12)", "(99+)", "(1 234)" at the start of `text`: its number, and the
// length it takes; nullopt-like {-1, 0} otherwise.
struct Parsed {
  int count = -1;
  size_t length = 0;
};

Parsed ParseCount(std::u16string_view text) {
  if (text.size() < 3 || (text[0] != u'(' && text[0] != u'[')) {
    return {};
  }
  const char16_t close = text[0] == u'(' ? u')' : u']';
  int count = 0;
  bool digits = false;
  for (size_t i = 1; i < text.size() && i < 12; ++i) {
    const char16_t c = text[i];
    if (c >= u'0' && c <= u'9') {
      digits = true;
      count = std::min(kMax, count * 10 + (c - u'0'));
    } else if (digits && (c == u' ' || c == u' ' || c == u' ' ||
                          c == u',' || c == u'.')) {
      // Thousands, as Gmail writes them.
    } else if (digits && c == u'+' && i + 1 < text.size() &&
               text[i + 1] == close) {
      // "99+".
    } else if (digits && c == close) {
      return {count, i + 1};
    } else {
      return {};
    }
  }
  return {};
}

bool StartsWithSeparator(std::u16string_view rest) {
  static constexpr std::array<std::u16string_view, 7> kSeparators = {
      u" - ", u" | ", u" – ", u" — ", u" · ", u" • ", u" / "};
  for (std::u16string_view separator : kSeparators) {
    if (rest.starts_with(separator)) {
      return true;
    }
  }
  return false;
}

}  // namespace

int NotificationCount(std::u16string_view title) {
  const std::u16string_view text =
      base::TrimWhitespace(title, base::TRIM_ALL);
  // At the start: "(3) YouTube".
  if (const Parsed start = ParseCount(text);
      start.count >= 0 && start.length < text.size() &&
      text[start.length] == u' ') {
    return start.count;
  }
  // Unread, without a count: "* Slack | …", "! Slack | …".
  if (text.size() > 2 && (text[0] == u'*' || text[0] == u'!') &&
      text[1] == u' ') {
    return 1;
  }
  // After a word, ending it or the title's first part:
  // "Boîte de réception (3) - … - Gmail", "Inbox (3)".
  for (size_t at = text.find(u" ("); at != std::u16string_view::npos;
       at = text.find(u" (", at + 1)) {
    const Parsed inner = ParseCount(text.substr(at + 1));
    if (inner.count < 0) {
      continue;
    }
    const std::u16string_view rest = text.substr(at + 1 + inner.length);
    if (rest.empty() || StartsWithSeparator(rest)) {
      return inner.count;
    }
  }
  return 0;
}

}  // namespace bro::spaces
