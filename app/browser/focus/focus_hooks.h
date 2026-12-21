#ifndef BRO_BROWSER_FOCUS_FOCUS_HOOKS_H_
#define BRO_BROWSER_FOCUS_FOCUS_HOOKS_H_

#include <memory>

class NotificationBlocker;

namespace content {
class NavigationThrottleRegistry;
}

namespace bro::focus {

// What Chromium asks the focus mode (focus_session.h), from Bro's patches:
// - the sites' notifications are held while it works (Chromium shows them
//   when it ends, as after a screen share);
// - a distracting site opened in a tab shows Bro's page instead, with
//   "Ouvrir quand même 5 min".
std::unique_ptr<NotificationBlocker> CreateNotificationBlocker();
void MaybeAddNavigationThrottle(content::NavigationThrottleRegistry& registry);

}  // namespace bro::focus

#endif  // BRO_BROWSER_FOCUS_FOCUS_HOOKS_H_
