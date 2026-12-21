#ifndef BRO_BROWSER_UI_ONBOARDING_H_
#define BRO_BROWSER_UI_ONBOARDING_H_

#include <string>

#include "base/functional/callback_forward.h"

class Profile;

namespace views {
class Widget;
}

namespace bro {

class SpacesController;

// The onboarding (docs/design/etape-3, "Bro - Onboarding"): a 1080 × 700
// window over `parent`'s screen, the prototype's welcome, five steps and end,
// drawn by a page (//bro/onboarding) with its own window buttons. `parent`
// is hidden meanwhile: only the onboarding shows. One at a time: shown
// again, it comes to the front.
void ShowOnboarding(Profile* profile, views::Widget* parent);

// At the first launch of `controller`'s profile (bro.onboarding_done unset):
// shows it, once. Not with --no-first-run (the tests' and tools' launches),
// unless --bro-onboarding-test. When Arc is on this Mac, its end asks
// whether to import Arc's Spaces and favorites (into `controller`).
void MaybeShowOnboardingAtFirstRun(SpacesController* controller,
                                   views::Widget* parent);
// Whether MaybeShowOnboardingAtFirstRun() will show it.
bool WillShowOnboardingAtFirstRun(Profile* profile);

// "Quoi de neuf dans Bro" (//bro/onboarding/news.js): the same window, over
// the browser's, which stays. `try_it` runs its "Essayer" (the name of one,
// in news.js), once it has closed.
using TryNewsCallback = base::OnceCallback<void(const std::string&)>;
void ShowNews(Profile* profile, views::Widget* parent, TryNewsCallback try_it);
// Whether to show it now: once after an update that brings some (kNews,
// bro.news_seen), never at the first launch (the onboarding is enough), nor
// with --no-first-run unless --bro-news-test.
bool TakeNewsToShow(Profile* profile);

// Mac: a frameless window that still minimizes and goes full screen
// (onboarding_mac.mm).
void PrepareOnboardingWindow(views::Widget* widget);
// Mac: makes `widget` see-through (or not), for the browser window, which
// must not appear before the onboarding even for a frame.
void ConcealWindowForOnboarding(views::Widget* widget, bool conceal);
// Mac: recomputes the window's shadow from what it draws (its corners).
void InvalidateOnboardingShadow(views::Widget* widget);

}  // namespace bro

#endif  // BRO_BROWSER_UI_ONBOARDING_H_
