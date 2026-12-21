#ifndef BRO_BROWSER_UI_TAB_NAVIGATION_H_
#define BRO_BROWSER_UI_TAB_NAVIGATION_H_

#include <optional>
#include <vector>

class BrowserWindowInterface;

namespace tabs {
class TabInterface;
}

// Keyboard tab navigation (⌘1…9, ⌘9, Ctrl+Tab) inside the active Space.
// Dependency-light: Chromium's browser commands ask it which tab to activate.
namespace bro {

class TabNavigationDelegate {
 public:
  virtual ~TabNavigationDelegate() = default;
  // The window's keyboard-reachable tabs, in sidebar order.
  virtual std::vector<tabs::TabInterface*> NavigableTabs() = 0;
};

// One delegate per window; pass nullptr to remove it.
void SetTabNavigationDelegate(BrowserWindowInterface* window,
                              TabNavigationDelegate* delegate);

enum class TabNavigation { kNext, kPrevious, kNumbered, kLast };

// The tab a navigation command should activate. std::nullopt: the window has
// no Bro sidebar, Chromium's own logic applies. A null tab: nothing to do.
std::optional<tabs::TabInterface*> NavigableTab(BrowserWindowInterface* window,
                                                tabs::TabInterface* active,
                                                TabNavigation navigation,
                                                int index = 0);

}  // namespace bro

#endif  // BRO_BROWSER_UI_TAB_NAVIGATION_H_
