#ifndef BRO_BROWSER_UI_SIDEBAR_STATE_H_
#define BRO_BROWSER_UI_SIDEBAR_STATE_H_

#include <memory>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "bro/browser/ui/bro_design_tokens.h"

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

class BrowserView;

namespace views {
class WebView;
}

namespace bro {

// Set to true on BrowserView and on its vertical tab strip region while Bro's
// sidebar hosts the toolbar's navigation buttons and location bar. The browser
// layout then gives the (now empty) top toolbar no space.
extern const ui::ClassProperty<bool>* const kToolbarInSidebarKey;

// Set on the vertical tab strip region while the focus mode shows only the
// page (focus_ui.h): the layout gives the sidebar no room, and the page the
// web zone's margin all around.
extern const ui::ClassProperty<bool>* const kSidebarHiddenKey;
bool IsSidebarHidden(const views::View* view);

// Set on the region of a hidden sidebar that floats over the page
// (sidebar_hide.h): how much of it is in, 0 (none) to 1000 (all). The layout
// lays it over the page, kSidebarFloatMargin from the window's edges, and
// leaves the page where it is.
extern const ui::ClassProperty<int>* const kSidebarFloatKey;
int SidebarFloatAmount(const views::View* view);
inline constexpr int kSidebarFloatMargin = tokens::kFloatingSidebarMargin;

// Set on the region while the docked sidebar slides out of the window (being
// hidden) or back in: how far out it is, 0 (in place) to 1000 (all out). The
// layout gives it that much less room, at its full width, slid to the left,
// and the page the rest.
extern const ui::ClassProperty<int>* const kSidebarSlideOutKey;
int SidebarSlideOut(const views::View* view);

// Set on the region while the sidebar shows something that needs another
// width than the user's (the library): that width, 0 for the user's.
extern const ui::ClassProperty<int>* const kSidebarWidthKey;
int SidebarWidth(const views::View* view);

// Kept dependency-free so Chromium's small layout targets can call it.
bool IsToolbarInSidebar(const views::View* view);

// Width the location bar leaves free at its right end, for a Bro view drawn
// over it (the ad blocker's shield). Set on the location bar.
extern const ui::ClassProperty<int>* const kAddressTrailingSpaceKey;
int AddressFieldTrailingSpace(const views::View* location_bar);

// Set on the location bar while it lies over a page bar's address (page_bar.h),
// which draws the site's name: the location bar then shows only its warnings,
// its permission chips and the page's actions. (Set too on that address, for
// the command bar to open centered on it.)
extern const ui::ClassProperty<bool>* const kAddressOverlayKey;
bool IsAddressOverlay(const views::View* view);

// Hue of the window's active Space, set on BrowserView (-1: none), and the
// rest of its tint (spaces::SpaceTint::theme()).
extern const ui::ClassProperty<int>* const kSpaceHueKey;
extern const ui::ClassProperty<int>* const kSpaceThemeKey;

// The window material's colors with the active Space's mixed in: a gradient
// over the whole window, from top to bottom.
struct FrameGradient {
  friend bool operator==(const FrameGradient&, const FrameGradient&) = default;

  SkColor top = SK_ColorTRANSPARENT;
  SkColor bottom = SK_ColorTRANSPARENT;
  // How much a strong tint covers the glass behind, which would wash it out:
  // 0 (as always) to 1.
  float cover = 0;
};
FrameGradient FrameGradientForSpace(const views::View* browser_view,
                                    SkColor frame_color);
// `frame_color` tinted by `hue` at `strength` (0 to
// spaces::SpaceTint::kMaxStrength): 10 % in light, 14 % in dark at the normal
// intensity, per the design system.
SkColor TintedFrameColor(int hue, int strength, SkColor frame_color);

// kSpaceHueKey changed on `browser_view`: its window recolors its material
// (Chromium's theme change skips it, the color provider being the same).
void NotifySpaceTintChanged(const views::View* browser_view);
base::CallbackListSubscription RegisterSpaceTintChanged(
    base::RepeatingCallback<void(const views::View* browser_view)> callback);

// The view of the Bro window (BrowserView with Bro's sidebar) that contains
// `view`, or null outside Bro windows.
const views::View* BroWindowViewFor(const views::View* view);

// Split view pages float on the window material like the single page: the
// active one has a ring in the Space's color, the other a hairline.
inline constexpr int kSplitRingThickness = 2;
SkColor SplitPageRingColor(const views::View* bro_window_view,
                           bool active,
                           bool dark);

// What tops a page in its card: the page's bar (page_bar.h), or, when the
// user hid it, a split page's small strip (split_page_strip.h). Made by Bro's
// sidebar code (registered with SetSplitStripFactory), hosted by Chromium's
// contents container above the page, at its preferred height; it shows and
// hides itself.
inline constexpr int kSplitStripHeight = 30;
inline constexpr int kPageBarHeight = 44;
class SplitStrip : public views::View {
  METADATA_HEADER(SplitStrip, views::View)

 public:
  // Refreshes it for the page under it (which may have changed), in a split
  // or alone, active or not.
  virtual void Update(bool in_split, bool active) = 0;
  // Whether `point` (in this view) is empty room, which drags the window.
  virtual bool IsPositionInWindowCaption(const gfx::Point& point) const = 0;
};
using SplitStripFactory = std::unique_ptr<SplitStrip> (*)(BrowserView*,
                                                          views::WebView*);
void SetSplitStripFactory(SplitStripFactory factory);
// Null when no factory is registered.
std::unique_ptr<SplitStrip> CreateSplitStrip(BrowserView* browser_view,
                                             views::WebView* contents_view);

// Whether the address field shows Chromium's bookmark star. Bro: no, pinned
// sites and favorites take its place.
bool ShowsBookmarkStar();

}  // namespace bro

#endif  // BRO_BROWSER_UI_SIDEBAR_STATE_H_
