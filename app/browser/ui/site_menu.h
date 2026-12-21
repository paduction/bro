#ifndef BRO_BROWSER_UI_SITE_MENU_H_
#define BRO_BROWSER_UI_SITE_MENU_H_

#include <string>

#include "base/functional/callback.h"

class BrowserView;
class GURL;

namespace content {
class WebContents;
}

namespace views {
class View;
}

namespace bro {

class SpacesController;

// "Menu du site", the page bar's right button (docs/BARRE-ADRESSE.md,
// like Arc's Site Control Center): share, capture, copy the link and read;
// the extensions; the site's ad blocker and its look. The rest about the
// site is a page further, "Réglages de ce site": its connection, automatic
// Picture-in-Picture, developer mode, permissions, cookies, and forgetting
// it. One at a time; it closes when it loses the focus.
class SiteMenu {
 public:
  // Under `anchor`, right-aligned with it. `contents` is the window's active
  // page. `on_closed` runs when it closes.
  static void Show(BrowserView* browser_view,
                   SpacesController* controller,
                   content::WebContents* contents,
                   views::View* anchor,
                   base::OnceClosure on_closed);
  static void Close();
  // A click on the button that opened it closes it (the click first takes
  // the focus away) rather than opening it again.
  static bool ClosedJustNow();
};

// macOS's sharing menu for `url`, under `anchor` (site_menu_mac.mm).
void SharePage(views::View* anchor,
               const GURL& url,
               const std::u16string& title);
// The same with a few words before the link, and the subject of an e-mail.
void ShareLink(views::View* anchor,
               const GURL& url,
               const std::u16string& words,
               const std::u16string& subject);

}  // namespace bro

#endif  // BRO_BROWSER_UI_SITE_MENU_H_
