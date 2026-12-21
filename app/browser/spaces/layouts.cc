#include "bro/browser/spaces/layouts.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace bro::spaces {

namespace {

base::DictValue WindowToValue(const LayoutWindow& window) {
  base::ListValue pages;
  for (const std::string& page : window.pages) {
    pages.Append(page);
  }
  return base::DictValue()
      // Not an int: display ids are 64 bits.
      .Set("display", base::NumberToString(window.display_id))
      .Set("screen", window.screen)
      .Set("x", window.place.x())
      .Set("y", window.place.y())
      .Set("width", window.place.width())
      .Set("height", window.place.height())
      .Set("fullscreen", window.fullscreen)
      .Set("space", window.space_id)
      .Set("pages", std::move(pages))
      .Set("stacked", window.stacked);
}

std::optional<LayoutWindow> WindowFromValue(const base::DictValue& dict) {
  LayoutWindow window;
  if (const std::string* display = dict.FindString("display")) {
    base::StringToInt64(*display, &window.display_id);
  }
  window.screen = std::max(0, dict.FindInt("screen").value_or(0));
  window.place = gfx::RectF(dict.FindDouble("x").value_or(0),
                            dict.FindDouble("y").value_or(0),
                            dict.FindDouble("width").value_or(1),
                            dict.FindDouble("height").value_or(1));
  window.fullscreen = dict.FindBool("fullscreen").value_or(false);
  if (const std::string* space = dict.FindString("space")) {
    window.space_id = *space;
  }
  if (const base::ListValue* pages = dict.FindList("pages")) {
    for (const base::Value& page : *pages) {
      if (page.is_string()) {
        window.pages.push_back(page.GetString());
      }
    }
  }
  window.stacked = dict.FindBool("stacked").value_or(false);
  return window;
}

}  // namespace

void RegisterLayoutsPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kLayoutsPref);
}

std::vector<Layout> LoadLayouts(PrefService* prefs) {
  std::vector<Layout> layouts;
  for (const base::Value& item : prefs->GetList(kLayoutsPref)) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* name = dict ? dict->FindString("name") : nullptr;
    const base::ListValue* windows = dict ? dict->FindList("windows") : nullptr;
    if (!id || !name || !windows) {
      continue;
    }
    Layout layout{*id, *name, {}};
    for (const base::Value& window : *windows) {
      if (const base::DictValue* window_dict = window.GetIfDict()) {
        if (std::optional<LayoutWindow> w = WindowFromValue(*window_dict)) {
          layout.windows.push_back(std::move(*w));
        }
      }
    }
    if (!layout.windows.empty()) {
      layouts.push_back(std::move(layout));
    }
  }
  return layouts;
}

void SaveLayouts(PrefService* prefs, const std::vector<Layout>& layouts) {
  base::ListValue list;
  for (size_t i = 0; i < layouts.size() && i < kMaxLayouts; ++i) {
    base::ListValue windows;
    for (const LayoutWindow& window : layouts[i].windows) {
      windows.Append(WindowToValue(window));
    }
    list.Append(base::DictValue()
                    .Set("id", layouts[i].id)
                    .Set("name", layouts[i].name)
                    .Set("windows", std::move(windows)));
  }
  prefs->SetList(kLayoutsPref, std::move(list));
}

void AddLayout(PrefService* prefs, Layout layout) {
  std::vector<Layout> layouts = LoadLayouts(prefs);
  auto same = std::ranges::find(layouts, layout.name, &Layout::name);
  if (same != layouts.end()) {
    layout.id = same->id;
    *same = std::move(layout);
  } else {
    layouts.push_back(std::move(layout));
  }
  SaveLayouts(prefs, layouts);
}

void RemoveLayout(PrefService* prefs, const std::string& id) {
  std::vector<Layout> layouts = LoadLayouts(prefs);
  std::erase_if(layouts, [&](const Layout& l) { return l.id == id; });
  SaveLayouts(prefs, layouts);
}

gfx::RectF PlaceIn(const gfx::Rect& bounds, const gfx::Rect& work_area) {
  if (work_area.IsEmpty()) {
    return gfx::RectF(0, 0, 1, 1);
  }
  gfx::Rect inside = bounds;
  inside.AdjustToFit(work_area);
  const float w = work_area.width();
  const float h = work_area.height();
  return gfx::RectF((inside.x() - work_area.x()) / w,
                    (inside.y() - work_area.y()) / h, inside.width() / w,
                    inside.height() / h);
}

gfx::Rect BoundsFor(const gfx::RectF& place, const gfx::Rect& work_area) {
  const float w = work_area.width();
  const float h = work_area.height();
  gfx::Rect bounds(
      work_area.x() + std::lround(std::clamp(place.x(), 0.f, 1.f) * w),
      work_area.y() + std::lround(std::clamp(place.y(), 0.f, 1.f) * h),
      std::lround(std::clamp(place.width(), 0.f, 1.f) * w),
      std::lround(std::clamp(place.height(), 0.f, 1.f) * h));
  bounds.set_size(gfx::Size(
      std::max(bounds.width(), std::min(kMinWindowSize.width(), work_area.width())),
      std::max(bounds.height(),
               std::min(kMinWindowSize.height(), work_area.height()))));
  bounds.AdjustToFit(work_area);
  return bounds;
}

std::vector<std::optional<size_t>> MatchWindows(
    const std::vector<LayoutWindow>& saved,
    const std::vector<OpenWindow>& open) {
  std::vector<std::optional<size_t>> match(saved.size());
  std::vector<bool> used(open.size(), false);
  auto take = [&](auto fits) {
    for (size_t i = 0; i < saved.size(); ++i) {
      for (size_t j = 0; !match[i] && j < open.size(); ++j) {
        if (!used[j] && fits(saved[i], open[j])) {
          match[i] = j;
          used[j] = true;
        }
      }
    }
  };
  take([](const LayoutWindow& s, const OpenWindow& o) {
    return !s.space_id.empty() && s.space_id == o.space_id;
  });
  take([](const LayoutWindow& s, const OpenWindow& o) {
    return s.display_id == o.display_id;
  });
  take([](const LayoutWindow&, const OpenWindow&) { return true; });
  return match;
}

}  // namespace bro::spaces
