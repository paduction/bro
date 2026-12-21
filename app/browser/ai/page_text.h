#ifndef BRO_BROWSER_AI_PAGE_TEXT_H_
#define BRO_BROWSER_AI_PAGE_TEXT_H_

#include <string>
#include <string_view>

// What Bro reads of a page it has not opened (a link's preview, a page
// watched): its HTML as the site sends it, without running any of it. Pure,
// for the unit tests.
namespace bro::ai {

struct PageText {
  PageText();
  PageText(const PageText&);
  PageText(PageText&&);
  PageText& operator=(const PageText&);
  PageText& operator=(PageText&&);
  ~PageText();

  std::string title;        // og:title, else <title>.
  std::string description;  // og:description, else the description.
  std::string image;        // og:image's address, as written.
  std::string charset;      // The one the page declares, if any.
  // What it says, a block a line, spaces collapsed; without its menus and
  // footer when something is left without them.
  std::string text;
  // It has a password's field.
  bool asks_password = false;
};

// Reads `html`, in UTF-8. One pass, bounded by its length; a tag never
// closed only ends at the end.
PageText ReadPage(std::string_view html);

// The charset `html` declares near its start ("iso-8859-1"), or empty.
std::string DeclaredCharset(std::string_view html);

// "&amp;", "&#233;", "&eacute;" → the characters.
std::string DecodeEntities(std::string_view text);

}  // namespace bro::ai

#endif  // BRO_BROWSER_AI_PAGE_TEXT_H_
