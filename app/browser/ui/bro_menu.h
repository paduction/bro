#ifndef BRO_BROWSER_UI_BRO_MENU_H_
#define BRO_BROWSER_UI_BRO_MENU_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_icons.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/rect.h"

namespace views {
class View;
}

namespace bro {

// The mockup's popover menu (BroWindow.dc.html, `ctx`): 256 px wide, rows of
// 28 px with a line icon and a shortcut, under a line of tiles for the main
// actions, accent-tinted hover, sub-pages with
// a back row and a grid of choices (colors, icons), and the drawn screen
// picker. One menu at a time; it closes when it loses focus or with Esc.
class BroMenu {
 public:
  struct Page;
  using PageFactory = base::RepeatingCallback<Page()>;

  struct Item {
    std::u16string text;
    std::optional<Icon> icon;
    // Icon color; default: secondary text.
    std::optional<SkColor> icon_color;
    // A color pastille instead of an icon, `dot_size` wide.
    std::optional<SkColor> dot;
    int dot_size = 11;
    // An emoji instead of an icon.
    std::u16string emoji;
    // A small file with a band of this color instead of an icon (the
    // shelf's downloads).
    std::optional<SkColor> file;
    // An image instead of an icon (a page's favicon), 16 px.
    ui::ImageModel image;
    // Shortcut ("⌥⌘S"), check mark or "›".
    std::u16string trailing;
    // Closes the menu, then runs.
    base::RepeatingClosure run;
    // Opens a sub-page instead.
    PageFactory page;
    // Dragging the row runs this (a drag of its file), then the menu closes.
    base::RepeatingClosure drag;
    // The row can be dragged up and down among the page's other rows that
    // have one (contiguous): dropped, this runs with its new place among
    // them (from 0), then the page is rebuilt, the menu still open.
    base::RepeatingCallback<void(size_t to)> move;
    bool enabled = true;
    bool separator_before = false;
    // An action's tile (Page::actions): the current choice.
    bool selected = false;
    // A small title above the row, which starts a group ("Hier").
    std::u16string section;
  };

  // A choice in a grid: a color pastille or an icon.
  struct Cell {
    std::u16string tooltip;
    std::optional<SkColor> dot;
    // A gradient pastille, from `dot` (top left) to this (bottom right).
    std::optional<SkColor> dot_end;
    int dot_size = 22;
    std::optional<Icon> icon;
    SkColor icon_color = SK_ColorBLACK;
    bool selected = false;
    // Keeps the menu open; the page is rebuilt to show the new choice.
    base::RepeatingClosure pick;
    // The pointer comes on the choice (true) or leaves it (false), to show
    // it before it is picked.
    base::RepeatingCallback<void(bool)> hover;
  };

  // The prototype's color wheel ("Couleur et ambiance", `ctx.ring`): a ring
  // of every hue, with a dot on the design system's own, which the knob
  // snaps to; in its center, the color on what it tints.
  struct HueRing {
    // The current hue (0–359); a neutral (no hue): no knob.
    int hue = 0;
    // The dots, magnetic within a few degrees.
    std::vector<int> ticks;
    // How far the wheel is turned clockwise: hue h sits at h + rotation
    // degrees from the top (a dot at the top and one at the bottom).
    int rotation = 0;
    // A hue's color, and the center's disc for it.
    base::RepeatingCallback<SkColor(int hue)> color;
    base::RepeatingCallback<SkColor(int hue)> center;
    // While the knob is dragged (or moved with the arrow keys), then when it
    // is released; the menu then shows the new hue.
    base::RepeatingCallback<void(int hue)> preview;
    base::RepeatingCallback<void(int hue)> pick;
  };

  // "Couleur et ambiance": a disc of colors and two linked knobs, the large
  // one for the top of the window, the small one for the bottom. Each has the
  // color under it, stronger towards the edge.
  struct TintPad {
    spaces::SpaceTint tint;
    // The disc's middle, where there is no tint.
    SkColor middle = SK_ColorWHITE;
    // While a knob is dragged, then when it is released; the menu then shows
    // the new tint.
    base::RepeatingCallback<void(const spaces::SpaceTint& tint)> preview;
    base::RepeatingCallback<void(const spaces::SpaceTint& tint)> pick;
  };

  // "Envoyer vers": the displays, drawn to scale, left to right.
  struct Screen {
    int number = 1;
    bool current = false;
    gfx::Size size;  // Drawn size.
    base::RepeatingClosure run;
  };

  struct Page {
    // Sub-page: a back row with this title.
    std::u16string title;
    // A paragraph under the title (confirmations).
    std::u16string text;
    // On top, side by side: the actions one reaches for most, each its
    // icon; its name, and `trailing`, at the end of the line when pointed at.
    std::vector<Item> actions;
    std::vector<Item> items;
    std::vector<Cell> cells;
    std::optional<TintPad> tint;
    // Rows under the cells, after a separator; they keep the menu open.
    std::vector<Item> footer;
    std::vector<Screen> screens;
  };

  // Opens the menu with its top-left corner at `screen_point` (moved to stay
  // on screen), over `parent`'s window. `accent`: the Space accent (hover).
  static void ShowAt(views::View* parent,
                     const gfx::Point& screen_point,
                     PageFactory root,
                     SkColor accent);
  // Opens it under `anchor`, right-aligned with it. `on_closed` runs when it
  // closes (the anchor shows itself pressed meanwhile).
  static void ShowBelow(views::View* anchor,
                        PageFactory root,
                        SkColor accent,
                        base::OnceClosure on_closed = {});
  // Opens it over `anchor`, left-aligned with it (a button at the bottom of
  // the window).
  static void ShowAbove(views::View* anchor,
                        PageFactory root,
                        SkColor accent,
                        base::OnceClosure on_closed = {});
  static void Close();
  static bool IsShowing();
  // Opens `page` in the open menu, as its item would (tests, keyboard).
  static void OpenPage(PageFactory page);
  // Whether a menu closed in the last moments: a click on the button that
  // opened it closes it (the click first takes the focus away) rather than
  // opening it again.
  static bool ClosedJustNow();

  // The color wheel alone, for another popover (boost_panel.h). `accent`: its
  // focus ring.
  static std::unique_ptr<views::View> MakeHueRing(const HueRing& ring,
                                                  SkColor accent,
                                                  bool dark);

  // `displays` (screen bounds, left to right) as Screen entries drawn to
  // scale; `current`: the window's display; `run(i)` sends to display i.
  static std::vector<Screen> MakeScreens(
      const std::vector<gfx::Rect>& displays,
      size_t current,
      base::RepeatingCallback<void(size_t)> run);
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_BRO_MENU_H_
