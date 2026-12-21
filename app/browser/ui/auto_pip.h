#ifndef BRO_BROWSER_UI_AUTO_PIP_H_
#define BRO_BROWSER_UI_AUTO_PIP_H_

#include <utility>
#include <vector>

class GURL;

namespace content {
class WebContents;
}

namespace gfx {
class Rect;
}

class Profile;

namespace bro {

// Picture-in-Picture follows the user: the video of a tab that was playing
// sound goes into PiP when another tab becomes active (another tab, another
// Space), and the PiP window closes when the user comes back to that tab.
//
// Unlike Chromium's AutoPictureInPictureTabHelper, it needs nothing from the
// site: the media session asks the page's player to enter PiP.
void OnActiveTabChanged(content::WebContents* old_contents,
                        bool old_contents_audible,
                        content::WebContents* new_contents);

// The same when the user leaves the window (for another app or another
// window) and comes back (closing only a PiP that leaving opened). `shown` are the pages the window shows (both
// halves of a split), with whether each plays sound. Leaving starts no PiP
// while one is open (one at a time: clicking the PiP window leaves the
// browser window too).
void OnWindowLeft(
    const std::vector<std::pair<content::WebContents*, bool>>& shown);
void OnWindowReturned(const std::vector<content::WebContents*>& shown);

// Sites excluded from the automatic PiP: Chromium's "automatic
// picture-in-picture" site setting, also listed in Settings › Privacy ›
// Site settings. Bro allows it by default; a user who blocks it by default
// there gets the opposite: only the allowed sites.
bool IsAutoPipExcluded(Profile* profile, const GURL& url);
// The command bar's "Désactiver / Réactiver le PiP automatique sur ce site".
void SetAutoPipExcluded(Profile* profile, const GURL& url, bool excluded);

// Bro's automatic PiP is the user's choice, not the site's: Chromium must
// not ask "wants to enter picture-in-picture automatically" over the video.
// Sets the default of that permission to allowed, unless the user changed it.
void AllowAutoPictureInPicture(Profile* profile);

// The PiP window's "Ouvrir dans une nouvelle fenêtre" button: the video's
// page leaves its window for a new one (the window itself when the page is
// all it shows), on the screen of the PiP window, and PiP ends. With
// `fullscreen` (its "Plein écran" button), the video itself goes full screen
// on that screen instead, the page moving only when its window is on
// another screen.
void OpenVideoInNewWindow(content::WebContents* contents,
                          const gfx::Rect& pip_bounds,
                          bool fullscreen);

}  // namespace bro

#endif  // BRO_BROWSER_UI_AUTO_PIP_H_
