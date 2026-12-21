#ifndef BRO_BROWSER_UI_WATCH_PANEL_H_
#define BRO_BROWSER_UI_WATCH_PANEL_H_

#include <string>

class BrowserView;

namespace content {
class WebContents;
}

namespace bro {

class SpacesController;

// Whether "Me prévenir si la page change" can be offered for the page of
// `contents` (a web page, the feature on, not a private window).
bool CanWatchPage(SpacesController* controller, content::WebContents* contents);

// "Me prévenir si la page change" (the command bar, the site's menu): what the
// user waits for, how often to look, "Suivre" (page_watcher.h), in a card at
// the top right of the page. It says why when the page cannot be watched.
void ShowWatchPanel(BrowserView* browser_view,
                    SpacesController* controller,
                    content::WebContents* contents);

// "Chaque heure", "Toutes les 6 h", "Chaque jour".
std::u16string WatchEveryLabel(int hours);

}  // namespace bro

#endif  // BRO_BROWSER_UI_WATCH_PANEL_H_
