#include "bro/browser/ai/page_text.h"

#include <algorithm>
#include <utility>

#include "base/containers/fixed_flat_map.h"
#include "base/containers/fixed_flat_set.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"

namespace bro::ai {

namespace {

constexpr size_t kMaxText = 60'000;
constexpr size_t kMaxField = 1'000;
// Under this, what is outside of the menus says too little: all is kept.
constexpr size_t kEnoughText = 200;

// Their contents are not the page's text. Up to their closing tag, whatever
// is inside.
constexpr auto kRaw = base::MakeFixedFlatSet<std::string_view>({
    "iframe", "noscript", "script", "style", "textarea", "title",
});

// Parts with tags of their own, left out: drawings, what is not shown.
constexpr auto kHidden = base::MakeFixedFlatSet<std::string_view>({
    "datalist", "select", "svg", "template",
});

// The same on every page of a site.
constexpr auto kAround = base::MakeFixedFlatSet<std::string_view>({
    "aside", "footer", "nav",
});

// They go on in the same line.
constexpr auto kInline = base::MakeFixedFlatSet<std::string_view>({
    "a",    "abbr", "b",    "bdi",  "bdo",  "cite", "code",   "data",
    "del",  "dfn",  "em",   "font", "i",    "ins",  "kbd",    "label",
    "mark", "q",    "s",    "samp", "small", "span", "strong", "sub",
    "sup",  "time", "u",    "var",  "wbr",
});

constexpr auto kEntities = base::MakeFixedFlatMap<std::string_view, uint32_t>({
    {"Agrave", 0xC0}, {"Ccedil", 0xC7}, {"Eacute", 0xC9}, {"Egrave", 0xC8},
    {"aacute", 0xE1}, {"acirc", 0xE2},  {"aelig", 0xE6},  {"agrave", 0xE0},
    {"amp", '&'},     {"apos", '\''},   {"auml", 0xE4},   {"bull", 0x2022},
    {"ccedil", 0xE7}, {"cent", 0xA2},   {"copy", 0xA9},   {"deg", 0xB0},
    {"eacute", 0xE9}, {"ecirc", 0xEA},  {"egrave", 0xE8}, {"euml", 0xEB},
    {"euro", 0x20AC}, {"gt", '>'},      {"hellip", 0x2026},
    {"iacute", 0xED}, {"icirc", 0xEE},  {"iuml", 0xEF},   {"laquo", 0xAB},
    {"ldquo", 0x201C}, {"lsquo", 0x2018}, {"lt", '<'},    {"mdash", 0x2014},
    {"middot", 0xB7}, {"nbsp", 0xA0},   {"ndash", 0x2013},
    {"ntilde", 0xF1}, {"oacute", 0xF3}, {"ocirc", 0xF4},  {"oelig", 0x153},
    {"ouml", 0xF6},   {"pound", 0xA3},  {"quot", '"'},    {"raquo", 0xBB},
    {"rdquo", 0x201D}, {"reg", 0xAE},   {"rsquo", 0x2019},
    {"szlig", 0xDF},  {"thinsp", 0x2009}, {"times", 0xD7},
    {"trade", 0x2122}, {"uacute", 0xFA}, {"ucirc", 0xFB}, {"ugrave", 0xF9},
    {"uuml", 0xFC},
});

struct Tag {
  std::string name;
  bool closing = false;
  bool self_closing = false;
  // Those read: their values as written.
  std::string_view property;  // Or name=.
  std::string_view content;
  std::string_view type;
  std::string_view charset;
};

// Adds text to lines: spaces collapsed, no empty line.
class Lines {
 public:
  void Add(std::string_view text) {
    for (size_t i = 0; i < text.size() && out_.size() < kMaxText; ++i) {
      // Spaces, and the no-break one (C2 A0).
      const bool no_break = text[i] == '\xC2' && i + 1 < text.size() &&
                            text[i + 1] == '\xA0';
      if (no_break || base::IsAsciiWhitespace(text[i])) {
        i += no_break ? 1 : 0;
        space_ = true;
        continue;
      }
      if (line_) {
        if (!out_.empty()) {
          out_ += '\n';
        }
      } else if (space_) {
        out_ += ' ';
      }
      line_ = space_ = false;
      out_ += text[i];
    }
  }
  void Break() { line_ = true; }

  std::string Take() {
    // Cut in the middle of a character, maybe.
    std::string whole;
    base::TruncateUTF8ToByteSize(out_, kMaxText, &whole);
    return whole;
  }

 private:
  std::string out_;
  bool line_ = true;
  bool space_ = false;
};

std::string Field(std::string_view value) {
  Lines line;
  line.Add(DecodeEntities(value));
  std::string cut;
  base::TruncateUTF8ToByteSize(line.Take(), kMaxField, &cut);
  return cut;
}

// Reads the tag at `html[at]` ('<' then a letter or '/'); `at` goes after its
// '>'.
Tag ReadTag(std::string_view html, size_t& at) {
  Tag tag;
  size_t i = at + 1;
  if (i < html.size() && html[i] == '/') {
    tag.closing = true;
    ++i;
  }
  while (i < html.size() && !base::IsAsciiWhitespace(html[i]) &&
         html[i] != '>' && html[i] != '/') {
    if (tag.name.size() < 32) {
      tag.name += base::ToLowerASCII(html[i]);
    }
    ++i;
  }
  while (i < html.size() && html[i] != '>') {
    if (base::IsAsciiWhitespace(html[i]) || html[i] == '/') {
      tag.self_closing = html[i] == '/';
      ++i;
      continue;
    }
    const size_t name_start = i;
    while (i < html.size() && !base::IsAsciiWhitespace(html[i]) &&
           html[i] != '>' && html[i] != '/' && html[i] != '=') {
      ++i;
    }
    const std::string_view name = html.substr(name_start, i - name_start);
    while (i < html.size() && base::IsAsciiWhitespace(html[i])) {
      ++i;
    }
    std::string_view value;
    if (i < html.size() && html[i] == '=') {
      ++i;
      while (i < html.size() && base::IsAsciiWhitespace(html[i])) {
        ++i;
      }
      if (i < html.size() && (html[i] == '"' || html[i] == '\'')) {
        const size_t end = std::min(html.find(html[i], i + 1), html.size());
        value = html.substr(i + 1, end - i - 1);
        i = std::min(end + 1, html.size());
      } else {
        const size_t value_start = i;
        while (i < html.size() && !base::IsAsciiWhitespace(html[i]) &&
               html[i] != '>') {
          ++i;
        }
        value = html.substr(value_start, i - value_start);
      }
    }
    tag.self_closing = false;
    if (base::EqualsCaseInsensitiveASCII(name, "property") ||
        (base::EqualsCaseInsensitiveASCII(name, "name") &&
         tag.property.empty())) {
      tag.property = value;
    } else if (base::EqualsCaseInsensitiveASCII(name, "content")) {
      tag.content = value;
    } else if (base::EqualsCaseInsensitiveASCII(name, "type")) {
      tag.type = value;
    } else if (base::EqualsCaseInsensitiveASCII(name, "charset")) {
      tag.charset = value;
    }
  }
  at = std::min(i + 1, html.size());
  return tag;
}

// Where `</name` starts from `at` on, or the end.
size_t FindClosing(std::string_view html, size_t at, std::string_view name) {
  while ((at = html.find("</", at)) != std::string_view::npos) {
    if (base::EqualsCaseInsensitiveASCII(html.substr(at + 2, name.size()),
                                         name)) {
      return at;
    }
    at += 2;
  }
  return html.size();
}

}  // namespace

PageText::PageText() = default;
PageText::PageText(const PageText&) = default;
PageText::PageText(PageText&&) = default;
PageText& PageText::operator=(const PageText&) = default;
PageText& PageText::operator=(PageText&&) = default;
PageText::~PageText() = default;

std::string DecodeEntities(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '&') {
      out += text[i];
      continue;
    }
    const std::string_view rest = text.substr(i + 1, 12);
    const size_t end = rest.find(';');
    uint32_t code = 0;
    if (end != std::string_view::npos && end > 0) {
      const std::string_view name = rest.substr(0, end);
      if (name[0] == '#') {
        const bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
        const bool read =
            hex ? base::HexStringToUInt(name.substr(2), &code)
                : base::StringToUint(name.substr(1), &code);
        if (!read) {
          code = 0;
        }
      } else if (const auto it = kEntities.find(name);
                 it != kEntities.end()) {
        code = it->second;
      }
    }
    if (code == '\t' || code == '\n' || code == '\r') {
      code = ' ';
    }
    if (code < 0x20 || !base::IsValidCodepoint(code)) {
      out += '&';
      continue;
    }
    base::WriteUnicodeCharacter(static_cast<base_icu::UChar32>(code), &out);
    i += end + 1;
  }
  return out;
}

std::string DeclaredCharset(std::string_view html) {
  // Browsers look at the first 1024 bytes; some pages declare it later.
  html = html.substr(0, 4096);
  for (size_t at = html.find('<'); at != std::string_view::npos;
       at = html.find('<', at)) {
    if (!base::EqualsCaseInsensitiveASCII(html.substr(at + 1, 4), "meta")) {
      ++at;
      continue;
    }
    const Tag tag = ReadTag(html, at);
    if (!tag.charset.empty()) {
      return base::ToLowerASCII(
          base::TrimWhitespaceASCII(tag.charset, base::TRIM_ALL));
    }
    // <meta http-equiv="Content-Type" content="text/html; charset=…">
    const std::string content = base::ToLowerASCII(tag.content);
    if (const size_t found = content.find("charset=");
        content.starts_with("text/html") && found != std::string::npos) {
      return std::string(base::TrimWhitespaceASCII(
          std::string_view(content).substr(found + 8), base::TRIM_ALL));
    }
  }
  return std::string();
}

PageText ReadPage(std::string_view html) {
  PageText page;
  page.charset = DeclaredCharset(html);
  std::string title;
  std::string description;
  Lines all;
  Lines own;
  // Inside how many of these elements.
  int hidden = 0;
  int around = 0;
  auto add = [&](std::string_view text) {
    if (hidden > 0) {
      return;
    }
    const std::string decoded = DecodeEntities(text);
    all.Add(decoded);
    if (around == 0) {
      own.Add(decoded);
    }
  };

  size_t at = 0;
  while (at < html.size()) {
    const size_t open = std::min(html.find('<', at), html.size());
    if (open > at) {
      add(html.substr(at, open - at));
    }
    at = open;
    if (at + 1 >= html.size()) {
      break;
    }
    const char next = html[at + 1];
    if (html.substr(at).starts_with("<!--")) {
      const size_t end = html.find("-->", at + 4);
      at = end == std::string_view::npos ? html.size() : end + 3;
      continue;
    }
    if (next == '!' || next == '?') {
      const size_t end = html.find('>', at);
      at = end == std::string_view::npos ? html.size() : end + 1;
      continue;
    }
    if (next != '/' && !base::IsAsciiAlpha(next)) {
      add("<");
      ++at;
      continue;
    }
    const Tag tag = ReadTag(html, at);
    if (!tag.closing && kRaw.contains(tag.name)) {
      const size_t end = FindClosing(html, at, tag.name);
      // The page's only: a drawing has its own.
      if (tag.name == "title" && title.empty() && hidden == 0) {
        title = Field(html.substr(at, end - at));
      }
      at = end;
      continue;
    }
    if (!tag.self_closing) {
      int* const depth = kHidden.contains(tag.name)   ? &hidden
                         : kAround.contains(tag.name) ? &around
                                                      : nullptr;
      if (depth) {
        *depth = std::max(0, *depth + (tag.closing ? -1 : 1));
      }
    }
    if (tag.name == "meta" && !tag.content.empty()) {
      const std::string property = base::ToLowerASCII(tag.property);
      std::string* const field = property == "og:title" ? &page.title
                                 : property == "og:description"
                                     ? &page.description
                                 : property == "og:image" ? &page.image
                                 : property == "description" ? &description
                                                             : nullptr;
      if (field && field->empty()) {
        *field = Field(tag.content);
      }
    }
    page.asks_password |=
        tag.name == "input" &&
        base::EqualsCaseInsensitiveASCII(tag.type, "password");
    if (!kInline.contains(tag.name)) {
      all.Break();
      own.Break();
    }
  }
  if (page.title.empty()) {
    page.title = std::move(title);
  }
  if (page.description.empty()) {
    page.description = std::move(description);
  }
  page.text = own.Take();
  if (page.text.size() < kEnoughText) {
    page.text = all.Take();
  }
  return page;
}

}  // namespace bro::ai
