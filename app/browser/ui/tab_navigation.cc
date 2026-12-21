#include "bro/browser/ui/tab_navigation.h"

#include <algorithm>

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"

namespace bro {

namespace {

base::flat_map<BrowserWindowInterface*, TabNavigationDelegate*>& Delegates() {
  static base::NoDestructor<
      base::flat_map<BrowserWindowInterface*, TabNavigationDelegate*>>
      delegates;
  return *delegates;
}

}  // namespace

void SetTabNavigationDelegate(BrowserWindowInterface* window,
                              TabNavigationDelegate* delegate) {
  if (delegate) {
    Delegates()[window] = delegate;
  } else {
    Delegates().erase(window);
  }
}

std::optional<tabs::TabInterface*> NavigableTab(BrowserWindowInterface* window,
                                                tabs::TabInterface* active,
                                                TabNavigation navigation,
                                                int index) {
  auto it = Delegates().find(window);
  if (it == Delegates().end()) {
    return std::nullopt;
  }
  const std::vector<tabs::TabInterface*> tabs = it->second->NavigableTabs();
  if (tabs.empty()) {
    return nullptr;
  }
  const auto current = std::ranges::find(tabs, active);
  const int count = static_cast<int>(tabs.size());
  const int position =
      current == tabs.end() ? -1 : static_cast<int>(current - tabs.begin());
  switch (navigation) {
    case TabNavigation::kNext:
      return tabs[(position + 1) % count];
    case TabNavigation::kPrevious:
      return tabs[(position <= 0 ? count : position) - 1];
    case TabNavigation::kNumbered:
      return index < count ? tabs[index] : nullptr;
    case TabNavigation::kLast:
      return tabs.back();
  }
  return nullptr;
}

}  // namespace bro
