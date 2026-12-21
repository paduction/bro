#include "bro/browser/ui/sidebar_state.h"

#include <algorithm>
#include <cmath>

#include "base/no_destructor.h"

#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "ui/base/class_properties.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/view.h"

namespace bro {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kToolbarInSidebarKey, false)
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kSidebarHiddenKey, false)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kSidebarFloatKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kSidebarSlideOutKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kSidebarWidthKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kSpaceHueKey, -1)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kSpaceThemeKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(int, kAddressTrailingSpaceKey, 0)
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kAddressOverlayKey, false)

bool IsToolbarInSidebar(const views::View* view) {
  return view && view->GetProperty(kToolbarInSidebarKey);
}

bool IsSidebarHidden(const views::View* view) {
  return view && view->GetProperty(kSidebarHiddenKey);
}

int SidebarFloatAmount(const views::View* view) {
  return view ? view->GetProperty(kSidebarFloatKey) : 0;
}

int SidebarSlideOut(const views::View* view) {
  return view ? view->GetProperty(kSidebarSlideOutKey) : 0;
}

int SidebarWidth(const views::View* view) {
  return view ? view->GetProperty(kSidebarWidthKey) : 0;
}

bool IsAddressOverlay(const views::View* view) {
  return view && view->GetProperty(kAddressOverlayKey);
}

int AddressFieldTrailingSpace(const views::View* location_bar) {
  return location_bar ? location_bar->GetProperty(kAddressTrailingSpaceKey)
                      : 0;
}

SkColor TintedFrameColor(int hue, int strength, SkColor frame_color) {
  const bool dark = color_utils::IsDark(frame_color);
  // Finer steps where the tint is soft.
  const float share = std::pow(
      std::clamp(strength, 0, spaces::SpaceTint::kMaxStrength) /
          static_cast<float>(spaces::SpaceTint::kMaxStrength),
      1.6f);
  return color_utils::AlphaBlend(
      spaces::AccentColor(hue), frame_color,
      dark ? 0.075f + 0.385f * share : 0.035f + 0.38f * share);
}

FrameGradient FrameGradientForSpace(const views::View* browser_view,
                                    SkColor frame_color) {
  const int hue = browser_view ? browser_view->GetProperty(kSpaceHueKey) : -1;
  if (hue < 0) {
    return {.top = frame_color, .bottom = frame_color};
  }
  const spaces::SpaceTint tint = spaces::SpaceTint::For(
      hue, spaces::kTintNormal, browser_view->GetProperty(kSpaceThemeKey));
  const float strongest = std::max(tint.strength, tint.end_strength) /
                          static_cast<float>(spaces::SpaceTint::kMaxStrength);
  return {.top = TintedFrameColor(hue, tint.strength, frame_color),
          .bottom = TintedFrameColor(tint.end_hue, tint.end_strength,
                                     frame_color),
          .cover = std::clamp((strongest - 0.55f) / 0.35f, 0.0f, 1.0f)};
}

namespace {

base::RepeatingCallbackList<void(const views::View*)>& TintChangedCallbacks() {
  static base::NoDestructor<
      base::RepeatingCallbackList<void(const views::View*)>>
      callbacks;
  return *callbacks;
}

}  // namespace

void NotifySpaceTintChanged(const views::View* browser_view) {
  TintChangedCallbacks().Notify(browser_view);
}

base::CallbackListSubscription RegisterSpaceTintChanged(
    base::RepeatingCallback<void(const views::View* browser_view)> callback) {
  return TintChangedCallbacks().Add(std::move(callback));
}

const views::View* BroWindowViewFor(const views::View* view) {
  for (; view; view = view->parent()) {
    if (IsToolbarInSidebar(view)) {
      return view;
    }
  }
  return nullptr;
}

SkColor SplitPageRingColor(const views::View* bro_window_view,
                           bool active,
                           bool dark) {
  const int hue =
      bro_window_view ? bro_window_view->GetProperty(kSpaceHueKey) : -1;
  if (active && hue >= 0) {
    return spaces::AccentColor(hue);
  }
  return dark ? tokens::kHairDark : tokens::kHairLight;
}

bool ShowsBookmarkStar() {
  return false;
}

namespace {
SplitStripFactory g_split_strip_factory = nullptr;
}  // namespace

void SetSplitStripFactory(SplitStripFactory factory) {
  g_split_strip_factory = factory;
}

std::unique_ptr<SplitStrip> CreateSplitStrip(BrowserView* browser_view,
                                             views::WebView* contents_view) {
  return g_split_strip_factory
             ? g_split_strip_factory(browser_view, contents_view)
             : nullptr;
}

BEGIN_METADATA(SplitStrip)
END_METADATA

}  // namespace bro
