#ifndef BRO_BROWSER_PROFILES_SPACE_PROFILES_H_
#define BRO_BROWSER_PROFILES_SPACE_PROFILES_H_

#include <map>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"

class BrowserWindowInterface;
class PrefService;
class Profile;

namespace content {
class BrowserContext;
class WebContents;
}

// The Spaces' profiles, as Arc's: Spaces on the same one share its sign-ins,
// history, passwords and extensions; every Space is on the common one until
// the user moves it.
//
// Each is a Chromium profile of its own, in "Bro Profile <id>" next to the
// common one. Bro's windows, Spaces and settings stay the common profile's:
// only the pages (their WebContents) are made in the Space's, so that a
// window shows Spaces of several profiles. Chromium expects a window and its
// tabs to be of one profile: patch 0078 has the places where that matters.
namespace bro::profiles {

// Whether `context` is a Space's profile, not the common one (nor private).
bool IsSpaceProfile(const content::BrowserContext* context);
// Its id (spaces::SpaceProfile::id); "" for the common one.
std::string IdOf(const content::BrowserContext* context);
// The profile whose windows show the pages of `profile`: the common one for
// a Space's, else `profile` itself.
Profile* WindowProfileOf(Profile* profile);
// That of the page `contents`, whose settings are Bro's (ad blocking, Boosts,
// WebKit sites…: the same in every Space).
Profile* BroProfileOf(content::WebContents* contents);
// The common profile and the loaded ones of its Spaces; only itself for a
// private window's.
std::vector<Profile*> Loaded(Profile* window_profile);
// `loaded` runs when a Space's profile has just been loaded.
base::CallbackListSubscription AddLoadedCallback(
    base::RepeatingCallback<void(Profile*)> loaded);
// Bro's search engine, the same in every Space, goes to the other profiles.
void ShareSearchEngine(Profile* window_profile);
// Whether a window of `window` may hold tabs of `tab`.
bool CanShareWindow(const content::BrowserContext* window,
                    const content::BrowserContext* tab);

// The profile `id` of `window_profile`'s Spaces, or null while it is not
// loaded; `window_profile` for "", and for a private window.
Profile* Find(Profile* window_profile, const std::string& id);
// As Find(), but never null: a page is better opened in the common profile
// than not at all.
Profile* Get(Profile* window_profile, const std::string& id);
// At startup, before the first window: those of the Spaces (their tabs come
// back in them). They stay loaded until Bro quits.
void LoadInUse(Profile* window_profile);
// Loads `id`, made on its first use; `done` with null when it cannot be.
void Load(Profile* window_profile,
          const std::string& id,
          base::OnceCallback<void(Profile*)> done);

// Erases `id` from this Mac: its sign-ins, history, passwords and extensions
// (its folder goes when Bro starts again). No Space may be on it.
void Delete(Profile* window_profile, const std::string& id);

// The profile (its id) that new tabs of `window` go to: the shown Space's,
// or a favorite's while one opens.
using IdProvider = base::RepeatingCallback<std::string()>;
void SetNewTabProfile(BrowserWindowInterface* window, IdProvider provider);
Profile* ForNewTab(BrowserWindowInterface* window, Profile* window_profile);
// The profile whose extensions `window` shows (its extensions row, their
// pop-ups and shortcuts): its shown Space's, set as it changes.
Profile* ExtensionsProfile(BrowserWindowInterface* window);
void SetExtensionsProfile(BrowserWindowInterface* window, Profile* profile);
// Session and tab restore: the profile of a tab saved with `tab_data`.
Profile* ForRestoredTab(Profile* window_profile,
                        const std::map<std::string, std::string>& tab_data);

}  // namespace bro::profiles

#endif  // BRO_BROWSER_PROFILES_SPACE_PROFILES_H_
