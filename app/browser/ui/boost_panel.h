#ifndef BRO_BROWSER_UI_BOOST_PANEL_H_
#define BRO_BROWSER_UI_BOOST_PANEL_H_

#include <string>

class BrowserView;

namespace bro {

class SpacesController;

namespace boosts {
struct Boost;
}

// "Boost": the look of the active page's site, changed without any code —
// its color, light and contrast, the dark mode, the font and the text's size,
// the elements hidden (SiteBoost::StartZap()) and, folded, some CSS. Every
// change shows in the page at once and is kept for the site.
//
// Opened from the site's menu and the command bar; one at a time, closed when
// it loses the focus or the page changes. Where Bro may not change the page
// (SiteBoost::EditableSite()), Show() does nothing.
class BoostPanel {
 public:
  static void Show(BrowserView* browser_view, SpacesController* controller);
  static void Close();
  // "Masquer des éléments", straight away; the panel opens once it is over.
  static void HideElements(BrowserView* browser_view,
                           SpacesController* controller);
};

// What `boost` changes, in a few words ("Couleur, police, 2 éléments
// masqués").
std::u16string BoostSummary(const boosts::Boost& boost);

}  // namespace bro

#endif  // BRO_BROWSER_UI_BOOST_PANEL_H_
