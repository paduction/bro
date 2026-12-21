#ifndef BRO_BROWSER_BOOSTS_BOOST_CSS_H_
#define BRO_BROWSER_BOOSTS_BOOST_CSS_H_

#include <string>
#include <string_view>

namespace bro::boosts {

struct Boost;

// What a font choice is in CSS; empty for the site's own.
enum class Font;
std::string_view FontFamilies(Font font);

// The user style sheet of `boost` for a document: whole for the page itself,
// without the colors for a frame in it (they lie over the page, frames
// included). Empty if it changes nothing. The dark mode and the text's size
// are not in it (//bro/renderer/boosts).
std::string MakeCss(const Boost& boost, bool main_frame);

// The user's own CSS, unable to load anything: url(), image-set() and their
// kin are renamed, so that Blink drops the declaration; of the at-rules, only
// those that group or animate rules stay.
std::string CleanCss(std::string_view css);
// Whether CleanCss() changes something in it.
bool HasBlockedCss(std::string_view css);

}  // namespace bro::boosts

#endif  // BRO_BROWSER_BOOSTS_BOOST_CSS_H_
