#include "bro/browser/spaces/tab_space_registry.h"

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"
#include "base/observer_list.h"
#include "base/strings/string_util.h"
#include "base/supports_user_data.h"
#include "content/public/browser/web_contents.h"

namespace bro::spaces {

namespace {

base::flat_map<int32_t, TabData>& Data() {
  static base::NoDestructor<base::flat_map<int32_t, TabData>> data;
  return *data;
}

base::flat_map<int32_t, TabData>& WindowData() {
  static base::NoDestructor<base::flat_map<int32_t, TabData>> data;
  return *data;
}

base::ObserverList<TabSpaceObserver>& Observers() {
  static base::NoDestructor<base::ObserverList<TabSpaceObserver>> observers;
  return *observers;
}

const char kRestoredDataKey[] = "bro.restored_data";

struct RestoredData : public base::SupportsUserData::Data {
  explicit RestoredData(TabData d) : data(std::move(d)) {}
  TabData data;
};

}  // namespace

void SetTabValue(tabs::TabHandle tab,
                 const std::string& key,
                 const std::string& value) {
  TabData& data = Data()[tab.raw_value()];
  auto it = data.find(key);
  if (value.empty()) {
    if (it == data.end()) {
      return;
    }
    data.erase(it);
  } else {
    if (it != data.end() && it->second == value) {
      return;
    }
    data[key] = value;
  }
  for (TabSpaceObserver& observer : Observers()) {
    observer.OnTabDataChanged(tab);
  }
}

std::optional<std::string> GetTabValue(tabs::TabHandle tab,
                                       const std::string& key) {
  auto it = Data().find(tab.raw_value());
  if (it == Data().end()) {
    return std::nullopt;
  }
  auto value = it->second.find(key);
  if (value == it->second.end()) {
    return std::nullopt;
  }
  return value->second;
}

void ForgetTab(tabs::TabHandle tab) {
  Data().erase(tab.raw_value());
}

void AddObserver(TabSpaceObserver* observer) {
  Observers().AddObserver(observer);
}

void RemoveObserver(TabSpaceObserver* observer) {
  Observers().RemoveObserver(observer);
}

void RememberRestoredData(content::WebContents* contents,
                          const std::map<std::string, std::string>& extra) {
  TabData data;
  for (const auto& [key, value] : extra) {
    if (base::StartsWith(key, kKeyPrefix) && !value.empty()) {
      data[key] = value;
    }
  }
  if (!data.empty()) {
    contents->SetUserData(kRestoredDataKey,
                          std::make_unique<RestoredData>(std::move(data)));
  }
}

TabData TakeRestoredData(content::WebContents* contents) {
  auto* restored =
      static_cast<RestoredData*>(contents->GetUserData(kRestoredDataKey));
  if (!restored) {
    return {};
  }
  TabData data = std::move(restored->data);
  contents->RemoveUserData(kRestoredDataKey);
  return data;
}

TabData GetDataForContents(content::WebContents* contents) {
  if (tabs::TabInterface* tab =
          tabs::TabInterface::MaybeGetFromContents(contents)) {
    auto it = Data().find(tab->GetHandle().raw_value());
    if (it != Data().end()) {
      return it->second;
    }
  }
  return {};
}

void SetWindowValue(int32_t window_id,
                    const std::string& key,
                    const std::string& value) {
  if (value.empty()) {
    if (auto it = WindowData().find(window_id); it != WindowData().end()) {
      it->second.erase(key);
    }
    return;
  }
  WindowData()[window_id][key] = value;
}

TabData GetWindowData(int32_t window_id) {
  auto it = WindowData().find(window_id);
  return it == WindowData().end() ? TabData() : it->second;
}

void NotifyWindowRestored(int32_t window_id,
                          const std::map<std::string, std::string>& extra) {
  TabData data;
  for (const auto& [key, value] : extra) {
    if (base::StartsWith(key, kKeyPrefix) && !value.empty()) {
      data[key] = value;
    }
  }
  if (data.empty()) {
    return;
  }
  for (TabSpaceObserver& observer : Observers()) {
    observer.OnWindowRestored(window_id, data);
  }
}

}  // namespace bro::spaces
